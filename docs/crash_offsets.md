# Crash offsets

The community keeps a list of offsets at which the original game crashes, each given as a module and
the offset from the Windows error dialog, with the cause as far as players and modders know it; the
source is the Starport wiki page "Crash Offsets". This document maps each offset to the decomp's code
and states the cause the code shows and what the decomp does in that case: in most cases it leaves
the bad item out and logs a line in `FLSpew.txt` that names the file, section or id to fix; where
the game cannot go on it stops with a message that names the cause.

The harness scenarios `tools/harnesses/fl_probe/scenarios/crash_*.ini` reproduce the data cases
that an ordinary run reaches (see [tools/harnesses/README.md](../tools/harnesses/README.md)).

Log lines carry the source file and line in front (`<file>(<line>) : *** ERROR: `); the tables give
the text after it. `<id>` stands for a hashed nickname printed as `0x%08x`.

## common.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| af690 | `INIReader::INIReader` (`src/Game/Common/INI/INIReader.cpp`) | The constructor writes past an INI reader object that the calling program allocated too small (FLHook allocates 1024 of the 5480 bytes). | Unchanged: the cause lies in another program; every reader in the decomp is sized by the compiler. | |
| 5e010 | `CFuse::UnBurn` (`src/Game/Common/Archetypes/Fuse.cpp`) | An `ignite_fuse` chain that leads back to the same fuse with the same sub-object and time (shipped in the `li_cruiser`, `br_destroyer`, `freeport7` and battleship fuse files) makes the inner `UnBurn` erase the burn the outer call is still working on. | Carries on: the burn is taken out before its actions are undone, so the inner call finds none. Valid data reaches it, so nothing is logged. | |
| e3f9d | `p_calloc` in the physics library (`src/ThirdParty/IVP`) | The allocation fails when the 32-bit process has no address space left. | Unchanged: memory exhaustion, no data cause. | |
| f24a0 | `IVP_VHash::RemoveElem` (`src/ThirdParty/IVP/ivp_utility/ivp_vhash.cpp`) | The original writes to address 0 on purpose when the element to remove is not in the hash. | Already handled: the decomp returns no element and the callers ignore it. Why an element would be missing is not known. | |
| 103141 | `IVP_Priority_Pool::Insert` (`src/ThirdParty/IVP/ivp_physics/ivp_hull_manager.cpp`) | An insert into an empty hull pool with an infinite key reads an entry far past the pool. | Carries on: an empty pool takes the entry as its head. Where the infinite hull value comes from is open. | |
| 603d6 | `IObjInspectImpl::IsTargetable` (`src/Game/Common/Objects/IObjInspectImpl.cpp`) | The inspect object holds an object that has been destroyed. | Unchanged: the holder that keeps the stale object is not known (see the open rows). | |
| 4f486 | `CObject::~CObject` (`src/Game/Common/Objects/Object.cpp`) | The per-class object list is already destroyed or overwritten when the object leaves it. No link to `.cmp` reading is visible. | Unchanged: cause not found (see the open rows). | |
| 10dea | `GoodInfoList::ReadGoodBlock` (`src/Game/Common/Archetypes/GoodList.cpp`) | A commodity or equipment good with no `equipment` line has no equipment archetype, and the loader reads through the missing archetype. | Carries on and logs: the good is left out; market lines that name it are skipped. | `<goods file>: [Good] <nickname> has no equipment line; the good is left out` |
| 91f38 | `PlayerData::LoadSaveRecord` (`src/Game/Server/CharacterFile.cpp`), fault in `CEqObjArchetype::GetUndamagedCollisionGroupList` | A blank or unknown `ship_archetype` in a save gives no ship archetype, and its collision groups are read through it. | Carries on and logs: the character is not loaded ("Failed to load saved game"). | `<save path>: [Player] ship_archetype = <value> names no ship; the character is not loaded` |
| 5be63 | `AsteroidField::Load` (`src/Game/Common/Objects/AsteroidField.cpp`), `CAsteroidExclusionZoneMgr::back` (`src/Game/Common/Universe/ExclusionZoneMgr.cpp`) | An exclusion line whose zone does not exist adds no zone, and the keys after it (`exclude_billboards`, `billboard_count`, `exclude_dynamic_asteroids`, `empty_cube_frequency`) go to the last zone of an empty list. | Carries on and logs: the keys apply to the zone the last exclusion line added; with none they are ignored. The client's nebula loader already tests this. | `AsteroidField linked to missing Exclusion Zone (<zone>) in file named (<file>)`, then per key `<file>: [Exclusion Zones] <key> follows no existing exclusion zone; the line is ignored` |
| 25cc9 | `PhySys::CController::Register` (`src/Game/Common/Physics/PhyController.cpp`) | A `.sur` part without a surface block builds no physics body, and a controller is then registered on the missing body. | Carries on and logs: the controller is not attached. | `An object of archetype <id> (<model file>) has no physics body; its controller is not attached` |
| 62555 | `ResolveLaneStart` (`src/Game/Common/Objects/IObjInspectImpl.cpp`), caller `CDockBehavior::RecomputeApproach` | A lane ring whose `prev_ring` and `next_ring` name no existing object has no next ring, and its position is read through the missing ring. | Carries on and logs: the dock with the ring is refused. | `Tradelane ring <id> has no prev_ring or next_ring that exists; docking with it is refused` |
| f20e3 | `CheckHullSynapsesAndReset` (`src/ThirdParty/IVP/ivp_physics/ivp_calc_next_psi_solver.cpp`) | The hull loop runs on an empty pool when a hull value is not a number or infinite, and calls through an entry past the pool. | Carries on: the loop stops on an empty pool. Where the bad hull value comes from is open. | |
| c22fe | `Reputation::LoadFeelings` (`src/Game/Common/Reputation/Reputation.cpp`) | The rep lines of a save's `[Group]` that `initialworld.ini` does not define go into a map that does not exist. | Already handled: the group's lines are skipped; a log line is added. | `<save file>: [Group] <nickname> names no group of the [Data] groups file (initialworld.ini); its rep lines are ignored` |
| aa91a | `EquipDesc::GetCargoSpaceOccupied` (`src/Game/Common/Equipment/EquipDesc.cpp`); `GoodInfoList::ReadGoodBlock` | A cargo item whose id names no equipment is measured through the missing archetype. A ship package's `addon` line that names no equipment puts such an item into the bought ship. | Carries on and logs: the goods loader leaves such an addon out; an item from a save or the network occupies no cargo space. | `<goods file>: [Good] <package> names addon <name>, which is no equipment; the addon is left out` / `Equipment <id> of a cargo item does not exist; the item occupies no cargo space` |
| 4aa02 | `CEqObj::LaunchPos` (`src/Game/Common/Objects/EqObj.cpp`) | The offset lies inside an instruction of the original and cannot be resolved. The function reads docking-sphere hardpoints and has no link to weapon models. | Unchanged: the offset cannot be resolved. | |
| 9143 | `CopyLoadout` (`src/Game/Server/Space/StarSystemObjects.cpp`), caller `CStarSystem::CreateSolar` | The loadout of a mission solar names no loadout in `loadouts.ini`, and the loadout is copied from the missing record. | Carries on and logs: the object is created without the loadout (the guard sits in the server's `CopyLoadout`). | `Loadout <id> of object <id> does not exist; the object is created without it` |
| 9fbeb | `CostumeDescriptions::GetCostumeGender` (`src/Game/Common/Reputation/CostumeDescriptions.cpp`) | A costume part id that no bodyparts file has is read through the missing part. `mbases.ini` and save files resolve their part names at load, so an unknown name there leaves the character out or the part empty; an id from the network reaches the function. | Carries on and logs: the part counts as one with no gender. | `Costume <body\|head\|left hand\|right hand> <id> names no body part of the bodyparts file; it counts as a part with no gender` |
| 4fe6c | `CLaunchAction::CLaunchAction` (`src/Game/Common/Objects/LaunchAction.cpp`), lookup in `IClientImpl::SendServerLaunch` (`src/Freelancer/Client/Space/IClientS.cpp`) | The server launches the player's ship from a base object the client's system file names differently, so the client has no such object. | Stops with a message: the player's ship cannot leave the base. | `The server launches the player's ship from object <id>, which this client's system files do not have; the game cannot go on` |
| 45c30 | `AsteroidField::PopulateAsteroidsInternal` (`src/Game/Common/Objects/AsteroidField.cpp`) | An `[Asteroids]` block of a system file names a zone the system does not have; the field is kept and its cubes are built from the missing zone. | Carries on and logs: the field is left out on the client and the server, and a field without zone creates no cubes. | `AsteroidField (<file>) linked to missing Zone (<zone>); the field is left out` |
| 96879 | `CGunArchetype::GetHPType` (`src/Game/Common/Archetypes/ArchetypeWeapons.cpp`) | A gun whose `projectile_archetype` does not exist reads its hardpoint type through the missing munition. | Carries on and logs: the gun fits no hardpoint. | `[Gun] <gun> names projectile_archetype <munition>, which does not exist; the gun fits no hardpoint` |
| f1e32 | `CheckHullSynapsesAndReset` (`src/ThirdParty/IVP/ivp_physics/ivp_calc_next_psi_solver.cpp`), inlined in `set_transformation` | The same loop as f20e3 on an empty pool. The note's speed threshold and hardpoints play no part. | Carries on: the same guard as f20e3. The source of the bad hull value is open. | |
| fc376 | `IVP_OV_Node::~IVP_OV_Node` (`src/ThirdParty/IVP/ivp_physics/ivp_ov_element.cpp`) | A node is removed from a parent that does not list it; the child count wraps and the removal reads past the list. | Carries on: the node is unlinked only when the parent lists it. Why the node is missing is open. | |
| fd32b | `IVP_OV_Tree_Manager::remove_ov_element` (`src/ThirdParty/IVP/ivp_physics/ivp_ov_element.cpp`) | The same removal as fc376 for an element its node does not list. | Carries on: the removal ends when the element is not found. Why the element is missing is open. | |
| c9b78 | `CRDLRefNode::Update` (`src/Game/Common/Text/RDLNodes.cpp`) | A text reference node points to a display list that has been freed. | Unchanged: there is nothing to test at the fault; which list is freed first is open. | |
| 97e93 | `LoadMotorSection` in `Archetype::LoadEquipment` (`src/Game/Common/Archetypes/ArchetypeLoader.cpp`) | A `[Motor]` section with no nickname takes the redefine path and calls through a motor that does not exist. The `force_gun_ori` and `requires_ammo` values play no part. | Carries on and logs: the section is left out. | `<equipment file>: [Motor] has no nickname; the section is left out` |
| 10dce | `GoodInfoList::ReadGoodBlock` (`src/Game/Common/Archetypes/GoodList.cpp`) | A good whose `equipment` line names an equipment that does not exist; the same failed lookup as 10dea. Goods missing from base markets are the effect of the left-out good. | Carries on and logs: the good is left out. | `<goods file>: [Good] <nickname> names equipment <equipment>, which does not exist; the good is left out` |
| 52753 | `CShip::Init` (`src/Game/Common/Objects/Ship.cpp`), lookup in `CELauncher::CELauncher` (`src/Game/Common/Equipment/ELauncher.cpp`) | A launcher whose projectile does not exist is created anyway, and the ship reads its ammunition settings through the missing munition. | Carries on and logs: the launcher is left out of the ship. | `Object(<ship arch>): launcher <gun> names projectile <munition>, which does not exist; the launcher is left out` |
| 5da50 | `CFuse::CFuse` copy (`src/Game/Common/Archetypes/Fuse.cpp`), callers `CClientEquippedObj::LightFuse`, `CSrvEqObj::LightFuse` | A fuse name that no fuse file defines is looked up without an end test, and an unrelated value is copied as a fuse. | Already handled: both callers test the lookup. | `Fuse(<id>) not found in FuseDB. Aborting.` |
| 44a99 | `AsteroidField::Load` (`src/Game/Common/Objects/AsteroidField.cpp`) | An `asteroid` line of a `[Cube]` names no asteroid archetype and is loaded through it. | Carries on and logs: the line is ignored. | `<field file>: [Cube] asteroid <nickname> names no asteroid archetype; the line is ignored` |
| f1e2a | `CheckHullSynapsesAndReset` (`src/ThirdParty/IVP/ivp_physics/ivp_calc_next_psi_solver.cpp`) | The same loop as f20e3; here the read of the entry past an empty pool itself faults. No model data is involved. | Carries on: the same guard as f20e3. | |
| 6c282 | `CFormationBehavior::Evaluate` (`src/Game/Common/AI/Behaviors/FormationBehavior.cpp`) | The walk along the formation leaders meets a leader that has been destroyed. | Unchanged: how a stale leader remains is not known (see the open rows). | |
| 10ac1 | `GoodInfoList::ReadGoodBlock` (`src/Game/Common/Archetypes/GoodList.cpp`) | A ship package's `hull` line names no good defined before it. | Carries on and logs: the package is left out. | `<goods file>: [Good] <package> names hull <name>, which is no earlier good; the good is left out` |
| 5d9d4 | `CFuse::CFuse` copy (`src/Game/Common/Archetypes/Fuse.cpp`) | The same failed fuse lookup as 5da50; for a mission solar it is the `death_comm` fuse that no fuse file defines. | Already handled: the callers test the lookup. | `Fuse(<id>) not found in FuseDB. Aborting.` |
| 1ace | `RoomData` copy (no counterpart in the decomp) | The instruction at the offset reads no game data and faults only with a damaged stack. No link to `.sur` data. | Unchanged: no data cause. | |
| b186 | map erase helper (no counterpart in the decomp) | The same as 1ace. | Unchanged: no data cause. | |

## content.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 490a5 | `CGcsConversationManager::QueueConversation` (`src/Game/Content/Comms/Gcs.cpp`) | The fault follows a failed allocation of a conversation; the dying-ships case does not reach it. | Unchanged: memory exhaustion. | |
| c45a2 | `SetLeaderGuideTargets` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`) | The instruction at the offset cannot fault in this build; the offset belongs to another build (probably the c458f case). | Unchanged: the offset cannot be resolved. | |
| 47bc4 | `CGcsFidgetConversation::CGcsFidgetConversation` (`src/Game/Content/Comms/GcsConversations.cpp`) | A formation leader or a single ship without a guide starts a fidget conversation that reads the missing guide. | Carries on: the conversation is dropped. Run-time state, no line. | |
| 5ccd4 | `Formation::IsPlayerSlot` (`src/Game/Content/Encounters/Formations.cpp`), callers `PlaceFormationBlocks`, `FormFormation` | An encounter's `formation` or `formation_by_class`, a `faction_prop.ini` formation line or a random encounter names a formation that `formations.ini` does not define. | Carries on and logs: the formation is not spawned, the faction line is left out. | `Encounter <id> names formation <id>, which does not exist; the encounter formation is not spawned` / `<faction_prop.ini>: [FactionProps] <aff> names formation <name>, which does not exist; the line is left out` / `Random encounter formation <id> does not exist; the formation is not spawned` |
| db0f1 | `PlaceCruising` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`) | A `patrol_path` encounter in a zone without `path_label` is placed on the zone's missing path. | Carries on and logs: the formation is not placed on a path; the other placements are tried, else it is not spawned. | `System <system>: zone <id> has a patrol_path encounter but no path_label; its formations are not placed on a path` |
| 9100f | `CSystemInfo::RebuildTradeLanes` (`src/Game/Content/Universe/SystemInfoTradeLanes.cpp`) | A ring vector is copied from a lane record that is no longer valid; the ring-to-lane map kept pointers into the lane list of the previous load. | Carries on: the map is emptied with the lanes. Whether this is the reported case is open. | |
| 9566d | `NpcArchFitsShipLine` (`src/Game/Content/NPCs/Cargo.cpp`), loader `CFactionProps::LoadFactionProps` (`src/Game/Content/NPCs/FactionProps.cpp`) | An `npc_ship` line of `faction_prop.ini` names no `[NPCShipArch]`, and its classes are read through it. Trade lanes play no part. | Carries on and logs: the line is left out at load. | `<faction_prop.ini>: [FactionProps] <aff> names npc_ship <name>, which does not exist; the line is left out` |
| c465f | `SetLeaderGuideTargets` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`) | The offset is no instruction start in this build; it comes from another build, as the note on mixed 1.0 and 1.1 files suggests. | Unchanged: the offset cannot be resolved. | |
| 55727 | `EncounterParameters::Spawn` (`src/Game/Content/Encounters/EncounterParameters.cpp`), loader `EncounterParameters::Load` | A `permutation` line names a formation index the file does not have. | Carries on and logs: the entry is left out of its permutation. | `<file>: [Creation] permutation line <n> names formation <i>, but the file has <n> [EncounterFormation] sections; the entry is left out` |
| e99458f | `SetLeaderGuideTargets` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`) | The offset lies outside the module. By the stated cause: a patrol leader whose faction no base on its path lists in `[BaseFaction]` has no dock point. | Already handled: the patrol gets no end point and does not dock. | |
| 12e10 | `SpawnBasePopCharacters` (`src/Game/Content/Bases/BasePop.cpp`), guard in `CContentBase::Load` (`src/Game/Content/Bases/BaseDB.cpp`) | A `[BaseFaction]` `npc` line names an npc that has no `[GF_NPC]` in the base's `[MBase]` block, and the npc's rooms are read from the missing entry. Costumes play no part. | Carries on and logs: the npc is left out of the faction. | `mBases.ini: [mBase] <base>: [BaseFaction] <faction> names npc <id>, which has no [GF_NPC]; the npc is left out` |
| 956e4 | `NpcArchFitsShipLine` (`src/Game/Content/NPCs/Cargo.cpp`) | The same missing `[NPCShipArch]` as 9566d. | Carries on and logs: the guard of 9566d. | as 9566d |
| 95598 | `GetShipLineFactions` (`src/Game/Content/NPCs/Cargo.cpp`), list built in `LoadFactionProps` | A reputation group of `initialworld.ini` without `[FactionProps]` is walked as an encounter faction. | Carries on and logs: the group is left out of the encounter factions. | `<faction_prop.ini>: reputation group <id> has no [FactionProps]; it is left out of the encounter factions` |
| 6c216 | `CPatrolRoute::Update` (`src/Game/Content/Guides/PatrolGuides.cpp`), guard in `EncounterParameters::SpawnFormation` | A `patrol_path` leader placed at a dock (any arrival other than `cruise`) has no path. | Carries on and logs: such a formation is not spawned. | `Encounter <id> has behavior patrol_path and an arrival other than cruise; a formation placed that way has no path and is not spawned` |
| 53b9f | `EncounterParameters::Load` (`src/Game/Content/Encounters/EncounterParameters.cpp`) | An encounter file without `[EncounterFormation]` reads the first formation of an empty list. A missing `[Creation]` does no harm. | Carries on and logs: the encounter spawns nothing. | `<file>: encounter <id> has no [EncounterFormation]; it spawns nothing` |
| d9151 | `CSystemInfo::GetEncounterParameters` (`src/Game/Content/Universe/SystemInfo.cpp`), guard in `ZonePopulation::ParseValue` | A zone's `encounter` names no `[EncounterParameters]` of the system, or one whose file cannot be opened. | Carries on and logs: the zone leaves the encounter and its faction lines out. | `<system ini> line <n>: [Zone] <zone> names encounter <name>, which has no [EncounterParameters] in the system; the encounter is left out` / `<system ini>: [EncounterParameters] <name> names file <file>, which cannot be opened; the encounter is left out` |
| c491f | `PlaceCruising` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`), blocks from `EncounterParameters::BuildFormationBlocks` | The first ship line of a formation rolls 0 ships, so the spawn has no leader. | Carries on and logs: such a spawn is dropped; the load reports a first ship line with a minimum below 1. | `<file>: the first ship line of [EncounterFormation] <i> has a minimum count of <n>; a spawn without a ship from it is dropped` |
| 63a98 | `LoadGenericScripts`, `LoadGcsExclusions` (`src/Game/Content/Bases/GenericScripts.cpp`) | A `GCSExcl.ini` script line before any `voice` line, or a `genericScripts.ini` script without a known `set_segment`, `set_gender` and `set_posture`, is stored outside the script table. Voice keys are not involved. | Carries on and logs: the line is left out. | `<file> line <n>: [GCS_Exclusions] script <name> has no voice line before it; the line is left out` / `<file> line <n>: [GenericScripts] script <name> has no known set_segment, set_gender or set_posture before it; the script is left out` |
| 639c6 | as 63a98 | The same copy as 63a98. | Carries on and logs: the guards of 63a98. | as 63a98 |
| c458f | `SetLeaderGuideTargets` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`) | A cruising leader whose path has no usable dock object picks from an empty list. | Already handled: the leader gets no dock point. | |
| bd173 | `CSpaceSupport::PrepareLoot` (`src/Game/Content/SpaceSupport/SpaceSupport.cpp`) | A good without its own `[mLootProps]` uses `default_commodity` or `default_equipment`; when that default record is missing too, the loot settings are read through it. | Carries on and logs: such an item drops nothing. | `lootprops.ini has no [mLootProps] default_equipment; loot without its own record is not dropped` |
| f7c2f | `BuildRmShipGroup` (`src/Game/Content/RandomMissions/RandomMissionGen.cpp`) | `RMLootInfo.ini` has no `[RMBonusLoot]` with a weight for the enemy faction at the mission's difficulty. | Carries on and logs: the ships spawn without bonus loot. | `RMLootInfo.ini has no [RMBonusLoot] with a weight for faction <id> at difficulty <d>; its random mission ships drop no bonus loot` |
| 49c95 | `CGcsDockHailHandler::HandleMessage` (`src/Game/Content/Comms/Gcs.cpp`) | A second space-support object in one process adds the shared dock hail handler twice, so each hail timer arrives twice and the second removes from an empty list. | Carries on: a handler is added once, and the timer removes only from a non-empty list. No data error. | |
| 1833f | `CMissionScript::ActivateTrigger` (`src/Game/Content/Missions/MissionScript.cpp`) | A `[Trigger]` without a `Cnd_` line has no condition, and activating it calls the missing condition. | Carries on and logs: the trigger is left out at load. | `<mission file>: [Trigger] <nickname> has no Cnd_ line; the trigger is left out` |
| 512ac | `CRandomMissionLoader::CollectZonesThroughJumps` (`src/Game/Content/RandomMissions/RandomMission.cpp`), guard in `PickObjectiveZone` | An offering faction without `[FactionProps]` is asked for its jump preference. | Carries on and logs: the faction's random missions are not offered. | `faction_prop.ini has no [FactionProps] for faction <id>; its random missions are not offered` |
| 1aa9f | `CMissionScript::OnPlayerMissionChanged` (`src/Game/Content/Missions/MissionScript.cpp`) | When the player's mission is cleared, the first objective is resent from an empty objective list. Why the list is empty is not traced. | Carries on and logs: nothing is resent. | `Mission controller <id>: player <n> has no objective when the player's mission ends; no objective is resent` (warning) |
| 89651 | `std::list::clear` in the shortest-path tables (`src/Game/Content/Universe/SystemConnections.cpp`) | A list node with a broken neighbour is met while a path table is cleared or copied. Reputation code does not reach these tables. | Unchanged: cause not found (see the open rows). | |
| 2d541 | `CActPobjIdle::Execute` (`src/Game/Content/Missions/MissionAct.cpp`) | `Act_PobjIdle` orders the player's ship, which does not exist while the player is docked or dead. The act concerns the player's ship only, no NPC. | Carries on and logs: the act does nothing. | `Act_PobjIdle: player <n> has no ship in space; the act does nothing` (warning) |
| 25cc9 | `CActLockDock::CActLockDock` (`src/Game/Content/Missions/MissionAct.cpp`) | The offset lies inside an instruction; the act uses no base pointer. | Unchanged: the offset cannot be resolved. | |
| 2fe8f | `std::list::erase` (68 functions share it, among them `CContentShipBase::CancelDirectives`, `src/Game/Content/NPCs/ContentShipBase.cpp`) | An erase meets an iterator that was already erased or belongs to a destroyed list. | Unchanged: which list is involved is not found (see the open rows). | |
| 55796 | `EncounterParameters::Spawn` (`src/Game/Content/Encounters/EncounterParameters.cpp`) | The offset is no instruction start; it is a return address, reached through a broken return or from another build. | Unchanged: the offset cannot be resolved. | |
| 55540 | `EncounterParameters::Spawn` (`src/Game/Content/Encounters/EncounterParameters.cpp`), pick in `Refresh` | Permutation weights that add up to 0 or less give no pick, and the spawn reads the entries past the last permutation. | Carries on and logs: the encounter spawns nothing. | `<file>: the [Creation] permutation weights add up to <sum>; the encounter spawns nothing` |
| f7bf2 | `BuildRmShipGroup` (`src/Game/Content/RandomMissions/RandomMissionGen.cpp`) | `VignetteCriticalLoot.ini` has no `[critical_loot]` for the group's faction with the needed type. | Carries on and logs: the offer is not made. | `VignetteCriticalLoot.ini has no [critical_loot] for faction <id> with type <type>; random missions that need it are not offered` |

## server.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 3954990 | `Server_GetLaunchPosition` (`src/Game/Server/Space/ObjectLookup.cpp`) | The offset lies outside the module. By the stated cause: a base with `universe.ini` and `mbases.ini` entries but no object in its system has no launch point (the fault of 14990). | Carries on and logs: the ship launches at the system's origin. | `Base <base> has no object in its system to launch from; the ship launches at the system's origin` |
| 78d3 | `pub::SpaceObj::Dock` (`src/Game/Server/Space/PubSpace.cpp`) | A dock request at an object that is no ship or solar (loot, a munition, an asteroid; a client can send any id) dequeues through the missing dock host. | Carries on and logs: the request is refused. | `Ship <id> asks to dock with object <id>, which is not a ship or solar; the request is refused` |
| 14990 | `Server_GetLaunchPosition` (`src/Game/Server/Space/ObjectLookup.cpp`) | A base with no object in its system gives no base position, and the launch point is computed from it. | Carries on and logs: the ship launches at the system's origin. | as 3954990 |
| 2c267 | `CStarSystem::ProcessDockQueue` (`src/Game/Server/Space/StarSystem.cpp`) | A ship deleted after it was queued to dock is still in the dock queue. | Carries on and logs: the dock is dropped. | `A ship queued to dock at base <id> no longer exists; its dock is dropped` |
| 2c290 | `CStarSystem::ProcessDockQueue` (`src/Game/Server/Space/StarSystem.cpp`) | The same as 2c267, with no player in the system. | Carries on and logs: the guard of 2c267. | as 2c267 |
| 76fdf | `PlayerData::LoadSaveRecord` (`src/Game/Server/CharacterFile.cpp`) | The save record's memory is damaged before it is freed. A character file can do that in two ways: a log value marked as nav marker is taken as a pointer, and a ninth or tenth accessory line writes past the costume. | Carries on and logs: the marker is left empty, accessories past eight are left out, a log count past the line's values ends the entry. Which of them produced the reported fault is open. | `<file>: a log line holds a nav marker for text <id>, which a character file cannot restore; the marker is left empty` / `<file>: [Player] has more than 8 accessory lines in one costume; accessory <name> is left out` / `<file>: a log line counts <n> values for text <id> but holds only <m>; the rest is left out` |
| 17f38 | `pub::SpaceObj::Create` (`src/Game/Server/Space/PubSpace.cpp`) | A ship's loadout id names no loaded loadout. | Carries on and logs: the ship is created without the loadout. | `Loadout <id> of a ship of archetype <id> does not exist; the ship is created without it` |
| ab670 | `Server_GetLaunchPosition` (`src/Game/Server/Space/ObjectLookup.cpp`) | The offset lies in the module's data. By the stated cause: the same base without object as 14990. | Carries on and logs: the guard of 14990. | as 3954990 |
| 2247f | `CSrvShip::ToggleCruise` (`src/Game/Server/Space/SrvShip.cpp`) | A ship without engine enters cruise. | Already handled: the request is refused. | |
| 22567 | `CSrvShip::ToggleThrusters` (`src/Game/Server/Space/SrvShip.cpp`) | A ship without engine switches its thrusters. | Already handled: the request is refused. | |
| f988 | `IServerImpl::SystemSwitchOutComplete` (`src/Game/Server/Space/IServerS.cpp`) | A gate's `goto` names an arrival object that the destination system does not hold. | Carries on and logs: the ship arrives at the system's origin. | `Gate <id> names arrival object <id> in system <id>, which does not exist; the ship arrives at the system's origin` |
| 1b221 | `pub::System::EnumerateConnections` (`src/Game/Server/Pub.cpp`) | A system with more than 10 jump gates and holes writes past the connection list. The list is built for the shortest-path tables and for random missions. | Carries on and logs: the connections past the tenth are left out. | `System <nickname> has more than 10 jump gates and jump holes; the ones past the 10th are left out of its connection list` |

## freelancer.exe

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 6100 | `PartCacheEntry::BuildFromWire` (`src/Freelancer/Client/Common/Graphics/PartCache.cpp`) | A `VMeshWire` uses a vertex past its mesh's vertices, or more vertices than it declares. | Carries on and logs: the part is left out of the wireframe. | `VMeshWire of VMeshData <crc> uses vertex <n> of a mesh with <n> vertices or more than its <n> remapped vertices; the part is left out of the wireframe` |
| 114764 | `TradeLaneRingRuntime::PlayTravelEffect` (`src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp`) | A `next_ring` names a solar that is no lane ring. | Already handled: the lane ends there. | |
| 58000 | `EquipVisualSet::Attach` (`src/Freelancer/Client/Space/Effects/EquipVisualSet.cpp`) | An item on a ship has an equipment id the client does not have. | Carries on and logs: the item is not shown. | `Equipment <id> on hardpoint <hp> of a ship is not an equipment archetype; it is not shown` |
| 54f08 | `GFScriptSequence::AddScript` (`src/Freelancer/Client/GameFlow/Thorn/ScriptSequence.cpp`) | A `.thn` script that cannot be opened. | Already handled: every user tests the script. | `Cannot load script file <path>` |
| 3bb07 | `ApplyLocationAudio` (`src/Freelancer/Client/GameFlow/LocationController.cpp`) | A location id that is no room of any base: a base's `start_room`, a saved location, a server start location or a room change. | Carries on and logs for a room change, a saved location and a server start location: the change is refused or the start room is used. Stops with a message when a base's own `start_room` is no room. | `Room change to location <id>, which is no room of any base, is refused` / `Location <id> of the player is no room of any base; the start room of base <id> is used` / `Start location <id> of base <id> is no room of any base; the base's start room is used` / message: `Base <id> has start room <id>, which is no room of the base in its base ini file; the game cannot go on` |
| 46909 | `CObjectProp::AttachEquipment` (`src/Freelancer/Client/GameFlow/ObjectProp.cpp`), guard in `CObjectProp::LoadLoadout` | A loadout item of a room prop names equipment that no equipment file has. | Carries on and logs: the item is left out. | `Loadout <name> names equipment <id>, which is not an equipment archetype; the item is left out` |
| e53ed | `CHUDTarget::DrawScanSweep` (`src/Freelancer/Client/Space/HUD/HUDTarget.cpp`) | The scan sweep's trail count is negative; only this function writes it and keeps it between 0 and 10. | Unchanged: the value needs a stray write into the target display or a freed display (see the open rows). | |
| 8381a | `CNNDealer::GetMaxBuyCount` (`src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp`) | A division by a price of 0. | Already handled: a price of 0 sets no credit limit. | |
| 1531ef | `PreloadObjectArchetype` (`src/Freelancer/Client/Space/Environment/StarSys.cpp`) | An `[Object]` archetype that no solar file defines. | Already handled: the object is skipped; the log now names the system file. | `<system file>: [Object] archetype = <name> names no solar archetype; it is not preloaded` |
| 25640 | `TextureRef::GetGPUHandle` (`src/Freelancer/Client/Common/Graphics/ShapeDB.cpp`), caller `CNebulaEffect::DrawExteriorBits` | The nebula's exterior shape is missing: the nebula file does not exist, has no `[Exterior]` shape, or names a shape in none of its texture panels. | Carries on and logs: the nebula has no exterior bits (the guard of 108853). | as 108853 |
| 1efa9 | `MouseDispatchEvents` (`src/Freelancer/Client/Common/Mouse.cpp`) | DirectInput 8 or its system mouse device cannot be created. | Stops with a message. | `DirectInput 8 cannot be created (error <hr>); the game cannot go on without the mouse` / `DirectInput 8 has no system mouse device (error <hr>); the game cannot go on without the mouse` |
| d1744 | `CHUD_ContactList::AddSolarContacts` (`src/Freelancer/Client/Space/HUD/HUD_ContactList.cpp`) | A system with no solar has no spatial index, and the contact list queries it. A missing system file is reported by the system loader. | Carries on: the system adds no solar contacts. An empty system is no data error, so nothing is logged. | |
| 80a9b | `CNNDealer::Update` (`src/Freelancer/Client/NeuroNet/Economy/NNDealer.cpp`) | The ship dealer's price and problem texts exist only when the player owns a ship. | Carries on: both lines are skipped without a ship. | |
| 108853 | `CNebulaEffect::DrawExteriorBits` (`src/Freelancer/Client/Space/Environment/NebulaEffect.cpp`), bits built by `CNebulaEffect::Rebuild` | With no nebula file or no usable exterior shape the exterior bits are drawn with shapes that were never set. | Carries on and logs: the nebula has no exterior bits; a weight pick past the last weight takes the last shape. | `unable to open nebula file <path>` / `<nebula file>: [Exterior] shape <name> is in none of the nebula's texture panels; the nebula has no exterior bits` |
| ed422 | `CHUDTargetableObjects::RebuildContacts` (`src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp`) | The player's ship has no scanner, and the scan list is read through the missing scanner. | Carries on: a ship without scanner has an empty scan list. | |
| 1b26b7 | `ClientWndProc` (`src/Freelancer/Client/Core/Window.cpp`) | Deactivating the window in full screen releases render resources before the render pipeline exists or after it is gone. | Already handled: the pipeline is tested. | |
| 13f4d7 | `CClientBeamGameobj::ActivateEffects` (`src/Freelancer/Client/Space/Objects/Munition.cpp`) | A munition's `const_effect` is in no effects file. | Carries on and logs: its shots have no effect. | `Munition <id> names const_effect <id>, which is in no effects file; its shots have no effect` |
| 14661b | `CClientShipGameobj::Find` (`src/Freelancer/Client/Space/Objects/GameObj.cpp`) | The server destroys a ship before the client handles its creation, and the client connects to the missing object. | Carries on: the creation is dropped with the existing warning. | `ShipCreate - CObject <id> not found.` |
| 13b395 | `MultiplayerCreateShip` (`src/Freelancer/Client/Space/IClientS.cpp`) | The server creates a ship with a ship archetype the client does not have. | Carries on and logs: the ship is left out. | `The server creates ship <id> with ship archetype <id>, which this client does not have; the ship is left out` |
| 12d1e4 | `CCliLauncherFX::PlayMuzzleFX` (`src/Freelancer/Client/Space/Effects/CliLauncher.cpp`) | A gun model without `HpFire01` has no barrel, and the muzzle flash reads the missing barrel. | Carries on: the flash is skipped; the existing line reports the model. | `<model> has no HpFire01 hardpoint.` |
| 13d55a | `IClientImpl::SendServerSystemSwitchOut` (`src/Freelancer/Client/Space/IClientS.cpp`) | The server switches the player's ship out through a gate or hole the client's system file does not have. | Stops with a message for the player's own ship; for other ships the existing line is logged. | `The server switches the player's ship out of the system through solar <id>, which this client's system files do not have; the game cannot go on` |
| 1469f6 | `CClientEquippedObj::InvokeServerSetTarget` (`src/Freelancer/Client/Space/Objects/EquippedObj.cpp`) | A target change is sent after the connection to the server was shut down. A system switch does not shut it down. | Carries on: the change is not sent. Which path changes the target then is open. | |
| 1aad50 | `CLoginMgr::FindCharacterByName` (`src/Freelancer/Client/Network/LoginMgr.cpp`) | A character name not in the list. | Already handled: the search ends at the list's end and the caller returns to character select. | |
| 7e244 | `CNNInventory::SelectRow` (`src/Freelancer/Client/NeuroNet/Economy/NNInventory.cpp`) | The offset is no instruction start; it comes from another build. Mission `[NPCShips]` are read by content.dll. | Unchanged: the offset cannot be resolved. | |

## alchemy.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 701b | `CNestedSingleRamp::Eval` (`src/Engine/Alchemy/Ramp.cpp`) | An outer time or key time that is not a number matches no key segment, and the blend reads past the last key. | Carries on and logs once per process: the last key's value is used. Where the bad time comes from is open. | `An Alchemy nested ramp is evaluated at outer time <t>, which lies in none of its key segments because it or a key time is not a number; the last key's value is used` |
| 1f3a6 | `CFXEffectObject::BindRec8Associates` (`src/Engine/Alchemy/FXEffectObject.cpp`) | A node pair of an effect names an id that no node of the effect has. | Carries on and logs: the pair is left out. | `Effect <name> pairs node <a> with node <b>, but the effect has no node with the first id; the pair is left out` |
| 187bc | `ApplyFieldsToPool` (`src/Engine/Alchemy/AppearancePool.cpp`), fed by `BindRec8Associates` | Two nodes of one name share an id, so an appearance-to-field pair finds a node that is no field. | Carries on and logs: the pair is refused. | `Effect <name> pairs node <a> with node <b>, but the second node is no field; two nodes may share one name; the pair is left out` |

## dalib.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 4353 | `CDPMsgList::Add` (`src/Engine/DALib/DPMsgList.cpp`) | A 12-byte allocation fails. | Unchanged: memory exhaustion. | |

## rendcomp.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 11163 | `CFVMeshPart::ChannelPresent` (`src/Engine/RendComp/FVMeshPart.cpp`) | A mesh part names mesh data that is not loaded, and its face groups are read through the missing data. | Carries on and logs once per id: the part has no geometry. | `A VMesh part names mesh data <crc>, which is not loaded; the part has no geometry` |

## engbase.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 124bd | `CEngineObject::GetInstanceParent` (`src/Engine/EngBase/EngineObject.cpp`) | An instance index whose instance has been released. | Unchanged: indices have no registry to test against; which caller keeps the index is open. | |
| 11731 | `CEngineObject::DestroyInstance` (`src/Engine/EngBase/EngineObject.cpp`) | The same instance is destroyed twice. | Carries on and logs: a second destroy is ignored. Which caller destroys twice is open. | `Engine: destroy_instance: instance <ptr> is already destroyed; the call is ignored` |
| 29f3 | `AnimPlayback::StoredDuration` (`src/Engine/EngBase/Anim.cpp`) | An animation binds none of its channels to the object it plays on. | Carries on and logs once per animation: the animation has no time. | `<animation> binds none of its channels to the object it plays on; the animation has no time` |

## flmaterials.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 5b33 | `CEnvMapMaterial::Bind` (`src/Engine/FLMaterials/FLMaterialClasses.cpp`) | The material that an environment-map material replaces has been released before the queued draw. No texture is involved. | Unchanged: the release is not confirmed (see the open rows). | |

## thorn.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 5dd2 | `ParseMotionEvent` in `ForeachEvent` (`src/Engine/Thorn/ThornLuaLoadParser.cpp`) | A motion event of a Thorn scene names a primary entity the scene does not have. | Carries on and logs: the event is left out. | `THORN: Event of type <n>(<name>) names primary entity "<name>", which the scene does not have; the event is left out.` |

## shading.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| f658 | `DecodeTGATexture` via `CTextureLibrary::LoadTGATexture` (`src/Engine/Shading/TextureLibrary.cpp`) | A TGA mip holds fewer bytes than its header describes (a run-length TGA or a cut-off file). The particle limits in `freelancer.ini` play no part. | Carries on and logs: the mip is left out. | `load_tga_mips: <tex>: mip <n> holds <size> bytes, fewer than its header describes (run-length TGA files are not supported); the mip is left out` |
| 12f1e | `CTextureLibrary::GetTextureFrame` (`src/Engine/Shading/TextureLibrary.cpp`) | A texture record that is no longer valid. A missing `puff_shape` gives no record, which the cloud draw tests. | Unchanged: no path to a bad record found (see the open rows). | |

## rp8.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 33b2f | D3DX8 block copy (no counterpart in the decomp) | Microsoft D3DX8 code copies compressed blocks of a texture whose size is no power of two. | Unchanged: the decomp's renderer uses its own loader, which copies whole blocks. | |

## ntdll.dll

| Offset | Function in the decomp | Cause | What the decomp does | Log or message |
|---|---|---|---|---|
| 3ff05 | none | An incompatible `d3d8.dll` wrapper damages the heap. | Unchanged: a foreign DLL. | |
| 11689 | `CEqObj::AllocEquip` (`src/Game/Common/Objects/EqObj.cpp`), loader `LoadEquipKey` (`src/Game/Server/CharacterFile.cpp`) | An `equip` or `cargo` line of a save whose archetype cannot be equipped is left out with the existing warning; no heap damage follows on the paths checked. | Unchanged: the heap damage is not found (see the open rows). | `alloc_equip: Archetype[<nickname>] not supported/equippable!` |
| 101b3 | voice and comm code (`src/Game/Content/Comms/GcsLines.cpp`, `src/Freelancer/Client/Space/HUD/HUDComm.cpp`) | Heap damage tied to NPC chatter; the chatter paths checked write within their buffers. | Unchanged: the heap damage is not found (see the open rows). | |
| 109d8 | `CCliObjArchetype::AssignRootMembers` (`src/Freelancer/Client/Common/CliArch.cpp`) | `inherit` on equipment copies the donor's LOD list pointer, so heir and donor free the same list at shutdown. Shield generators carry LOD ranges in the shipped data. | Carries on: the heir gets its own copy of the list. The data is valid, so nothing is logged. | |
| 118ca | none | Heap damage with no cause stated. | Unchanged: no tie to the game's code or data. | |
| 109fb | none | Heap damage with no cause stated; it lies in the free path where a double free such as 109d8 surfaces. | Unchanged: no data cause. | |
| 11669 | none | Heap damage with no cause stated. | Unchanged: no tie to the game's code or data. | |
| 109f9 | none | As 109fb. | Unchanged: no data cause. | |
| 864ba | `ArchGroupManager::DestroyLowerGroups` (`src/Game/Common/Objects/ArchGroupManager.cpp`) | Destroying a collision group deletes a live lower group, and the walk then steps onto the erased entry. | Already handled: the walk resumes at a valid entry. | `DestroyLowerGroups(<group>): Deleting UnDead lower group[<group>].` |
| 4591f | none | An access violation described as NPC related. | Unchanged: the offset cannot be resolved. | |

## Rows left open

- common 603d6: the inspect object holds a destroyed object; which holder keeps it is not known.
- common 4f486: the per-class object list is destroyed or overwritten before the last object leaves it; static teardown order is a candidate.
- common 6c282: a formation leader watcher holds a destroyed ship; the watchers should clear on destruction.
- common c9b78: a text reference node outlives its display list. Candidates are chat and multiplayer interface windows that outlive the chat message store, and rows that keep a reference after a message entry is reused.
- common 103141, f20e3, f1e32, f1e2a: guarded where they fault; the infinite or undefined hull value comes from an object's motion, and its source is open.
- common fc376, fd32b: guarded; why a node or element is missing from its parent is open.
- content 89651: a path table list breaks; the containers involved show no double free or overrun.
- content 2fe8f: one of 68 lists meets a stale iterator; the directive lists keep their iterators valid on the paths read.
- content 9100f: guarded against stale ring pointers after a reload; whether this is the reported case is open.
- server 76fdf: both ways a character file damages the record are guarded; which one caused the report is open.
- freelancer e53ed: the scan sweep count can go wrong only through a stray write or a freed target display.
- freelancer 1469f6: guarded; the path that changes the target after the connection is shut down is open.
- engbase 124bd: a released instance index is used by `GetRoot` or `IsDescendant`; the caller is open.
- engbase 11731: guarded against a second destroy; the caller is open, and a reused pool slot cannot be detected.
- alchemy 701b: guarded; the source of the undefined outer time is open.
- flmaterials 5b33: a material released before the queued draw binds is likely, since the batcher keeps a borrowed copy of the draw context; not confirmed.
- shading 12f1e: no path to a bad texture record found.
- ntdll 11689, 101b3: the heap damage the community ties to equipment lines and NPC chatter is not found on the paths checked.

## Further places guarded in the same pass

common.dll:
- `RedefineLiveRecord` (`src/Game/Common/Archetypes/ArchetypeLoader.cpp`): a `[Simple]`, `[Ship]`, `[Solar]` or equipment section without nickname is left out.
- `GetLootableZone` (`src/Game/Common/Objects/AsteroidField.cpp`): a field without zone has no loot zone.
- `CEqObj::LoadArchGroups` (`src/Game/Common/Objects/EqObj.cpp`): a collision group id the archetype does not have (server and client data differ) is left out.
- `ArchGroup::AttachDamageObjs` (`src/Game/Common/Objects/ArchGroupManager.cpp`): a `dmg_obj` or `group_dmg_obj` that names no `[Simple]` is left out.
- `BaseData::SetMarketGood` (`src/Game/Common/Bases/BaseData.cpp`): an unknown good leaves the market unchanged.
- `CDockBehavior::RecomputeApproach` (`src/Game/Common/AI/Behaviors/DockBehavior.cpp`): a lane ring whose model lacks `HpRightLane` or `HpLeftLane` refuses the dock.
- PhySys queries and impulses (`src/Game/Common/Physics/PhySysQuery.cpp`): an object without physics body answers zero and ignores changes.
- `CSolar::InitPhysics` (`src/Game/Common/Objects/Solar.cpp`): a `.sph` solar without positive `solar_radius` is logged.
- `CEqObj::LaunchPos` (`src/Game/Common/Objects/EqObj.cpp`): a `docking_sphere` whose hardpoint the model lacks launches from the object's own position.

content.dll:
- `CGcsDockHailHandler::HandleMessage` (`src/Game/Content/Comms/Gcs.cpp`): a system without record hails nobody.
- `EncounterParameters::Load` (`src/Game/Content/Encounters/EncounterParameters.cpp`): a `feeling_to_formation` index past the formations is ignored.
- `CSpaceSupport::PrepareLoot` (`src/Game/Content/SpaceSupport/SpaceSupport.cpp`): a system without record leaves the loot as it is.
- `CRandomMissionLoader::CollectZonesThroughJumps` (`src/Game/Content/RandomMissions/RandomMission.cpp`): a jump whose `goto` names no system is skipped.
- `PlaceCruising` (`src/Game/Content/SpaceSupport/SpawnPlacement.cpp`): a zone whose path has no segment in it places no patrol on a path.
- `CSystemInfo` `[EncounterParameters]` loader (`src/Game/Content/Universe/SystemInfo.cpp`): a file that cannot be opened is logged.
- `CGcsLineCombatRetreatTowards` (`src/Game/Content/Comms/GcsLines.cpp`): a fleeing leader without guide drops the conversation.
- `CMissionObject::SpawnMissionShipGroup` (`src/Game/Content/Missions/MissionObjectSpawn.cpp`): a `random_name` ship whose affiliation has no `[FactionProps]` takes the `[NPC]`'s name.
- `CSystemInfo::SpawnTradeLaneAttack` (`src/Game/Content/Universe/SystemInfoTradeLanes.cpp`): no lane attack when the encounter has no faction with props, no formation, no hostile faction with a weight, or no encounter left.
- `BuildRmShips` (`src/Game/Content/RandomMissions/RandomMissionGen.cpp`): a faction without props or fighters formation offers no random missions; `CRmRuntimeMachine::SpawnShipGroup` relies on it.
- `CRandEncTLParams::SpawnLaneFormation`, `CRandEncTLPopulator::Accept` (`src/Game/Content/Encounters/RandomEncounters.cpp`): no lane formation without a path segment or ship; a docked player arms no attack.
- `CContentBase::Load` (`src/Game/Content/Bases/BaseDB.cpp`): a `[GF_NPC]` without nickname, body, voice or `individual_name` is left out.
- `CActDockRequest::Execute`, `CActPlayerForm::Execute` (`src/Game/Content/Missions/MissionAct.cpp`): the act does nothing without the player's ship (or the NPC).

server.dll:
- `pub::SpaceObj::Create`, `pub::SpaceObj::CreateSolar` (`src/Game/Server/Space/PubSpace.cpp`): a ship or solar archetype that does not exist creates nothing.
- `CopyLoadout` (`src/Game/Server/Space/StarSystemObjects.cpp`): an object whose loadout does not exist is created without it.
- `pub::SpaceObj::CreateLoot` (`src/Game/Server/Space/PubSpace.cpp`): loot contents that are no equipment create nothing.
- `pub::SpaceObj::InstantDock` (`src/Game/Server/Space/PubSpace.cpp`): a request with an object that is no ship, a host in transit or a port past the docking spheres is refused.
- `pub::SpaceObj::Dock` (`src/Game/Server/Space/PubSpace.cpp`): a requester that is no ship gets no answer.
- `SrvAsteroidSystem::Load` (`src/Game/Server/Space/SrvAsteroid.cpp`): a field without zone is left out.
- `Server_GetLaunchPosition` (`src/Game/Server/Space/ObjectLookup.cpp`): a `starting_ring` that names no solar launches at the saved position.
- `CSrvEqObj::ApplyGroupEntry` (`src/Game/Server/Space/SrvEqObjDamage.cpp`): a damage entry for a group that is gone is skipped.
- `CTumbleAction::Trigger` (`src/Game/Server/ServerFuse.cpp`): `engine_kill` on a ship without engine deactivates nothing.
- `IServerImpl::SystemSwitchOutComplete` (`src/Game/Server/Space/IServerS.cpp`): a gate whose `goto` names a system not in `universe.ini` disconnects the player in multiplayer and stops single player with a message.

freelancer.exe:
- `StarSysLoadINI` (`src/Freelancer/Client/Space/Environment/StarSys.cpp`): a `[Nebula]` whose zone the system does not have is left out.
- `CliAsteroid::DrawNearField`, `CliAsteroidCreateAndLoad` (`src/Freelancer/Client/Space/Environment/CliAsteroid.cpp`): a field without zone is left out of the client.
- `CHUDTargetableObjects::SetTarget` (`src/Freelancer/Client/Space/HUD/HUDTargetableObjects.cpp`): a watched object that is no ship has no scanner.
- `HUDCameraScanVisits` (`src/Freelancer/Client/Space/Cameras/GameCam.cpp`): a system without solar skips the solar pass.
- `CClientSolarGameobj::Find` (`src/Freelancer/Client/Space/Objects/GameObj.cpp`): a solar the server destroyed before its creation is dropped.
- `CCliLauncherFX::PlayMuzzleFX` (`src/Freelancer/Client/Space/Effects/CliLauncher.cpp`): a launcher without client companion shows no muzzle effect.
- `CCliLauncherFX::FireBarrelAim`, `CCliMedAsteroidGameobj::ReportCollision`, `CCliDynamicAsteroidGameobj` mining, `CSpaceApp::UpdateSpaceDocking`, `ProcessPendingSystemSwitch` (`src/Freelancer/Client/Space`): nothing is sent once the server connection is shut down.
- `MultiplayerCreateSolar` (`src/Freelancer/Client/Space/IClientS.cpp`): a solar archetype the client does not have is logged.
- `NebulaClouds::Construct` (`src/Freelancer/Client/Space/Environment/NebulaClouds.cpp`): a `[Clouds]` section without `puff_shape` draws no clouds.
- `EnterClientLocationBase`, `SetClientLocationBase` (`src/Freelancer/Client/GameFlow/LocationController.cpp`): a player base without base ini file stops the game with a message.

alchemy.dll:
- `CRampColorRamp::EvalRGB`, `EvalPacked` (`src/Engine/Alchemy/Ramp.cpp`): the guard of 701b.
- `CFXEffectObject::BindRec8Associates`, `InstantiateNodesFromArchetype`, `AttachAlchemyTree` (`src/Engine/Alchemy/FXEffectObject.cpp`): an emitter paired with a node that is no appearance, a transform node the effect does not have and a node under a missing parent are logged and left out.

rendcomp.dll:
- `CFVMeshPart::TriangleCount`, `CFVMeshPartRenderable::CopyIndices`, `CFVMeshPart::Claim` (`src/Engine/RendComp/FVMeshPart.cpp`): a part without mesh data answers no geometry; a part without readable `VMeshRef` is left out.

engbase.dll:
- `AnimPlayback::EvalStoredTyped` (`src/Engine/EngBase/Anim.cpp`): the guard of 29f3.

thorn.dll:
- `ForeachEvent` (`src/Engine/Thorn/ThornLuaLoadParser.cpp`): a positioned sound with a missing primary entity is left out.

shading.dll:
- `CTextureLibrary::LoadTGATexture` (`src/Engine/Shading/TextureLibrary.cpp`): a mip name past `MIP9`, a texture without readable `MIP0` and a texture with too many mips are refused without stale state.
