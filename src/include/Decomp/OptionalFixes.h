// Switches for the optional fixes: corrections of retail defects that the player can see.
//
// A retail defect whose correction visibly changes how the stock game looks or plays is not
// corrected by default: a normal build is the retail-faithful game. Each such fix sits behind
// one FL_FIX_... macro that is 0 unless it is switched on, one by one with /DFL_FIX_NAME=1 on the
// compiler command line (MSVC also reads /D options from the CL environment variable) or all at
// once with /DFL_OPTIONAL_FIXES_ALL (or =1; =0 leaves them off, as an unset macro does). The code
// tests the macro with #if at the place of the fix and keeps retail's code in the #else branch.
// FL_FIX_NEAR_SHIP_UPDATE_ONCE, the last entry, is the exception: it is 1 unless it is set to 0.
//
// Decomp-only: no retail counterpart; with every macro at 0 the code is retail's.

#pragma once

#if defined(FL_OPTIONAL_FIXES_ALL) && FL_OPTIONAL_FIXES_ALL
#define FL_OPTIONAL_FIXES_DEFAULT 1
#else
#define FL_OPTIONAL_FIXES_DEFAULT 0
#endif

// Jump tunnel blue colour. Retail samples the red offset curve a second time for the blue channel
// of every tunnel vertex (CGateTunnel::EmitLayer) and
// never reads the blue curve that min_rgb / max_rgb blue of gate_tunnel.ini build, so the blue
// range of a tunnel has no effect. The fix samples the blue curve. For the player: the only
// tunnel the stock game shows (gate_tunnel_bretonia, every jump gate and hole; blue offset 30 to
// 100 of 255, layer blues 200 and 255, brightness factor 0.5 to 1.0, the sum capped at 255) gets
// its blue walls brighter: the inner layer by 15 to 50% (one third at the middle of the offset
// range) where the cap is not reached, at most 27% where it is; the outer layer, whose blue is
// already 255, only where the brightness factor is below 1, by up to 12 to 39%, shrinking to
// nothing as the factor approaches 1. The blue also varies along the tunnel; red and green do
// not change. Code:
// src/Freelancer/Client/Space/Effects/GateTunnel.cpp, CGateTunnel::EmitLayer.
#ifndef FL_FIX_GATE_TUNNEL_BLUE
#define FL_FIX_GATE_TUNNEL_BLUE FL_OPTIONAL_FIXES_DEFAULT
#endif

// Star zone occlusion fade keys. Retail stores zone_occlusion_fade_in / _out of stararch.ini into
// the intensity fade fields (CStarSphere::Load) and tests the zone
// fields for 0, so the zone fades keep their default of 2 s and the intensity fades take the
// zone keys' values. The fix stores the keys into the zone occlusion fields. For the player: 36 of
// the 38 stock stars (every system's sun but two) change twice. The lens flare follows an object
// that passes in front of the sun at once instead of about a second after the corona, and the
// glare fades out and back in 1 s instead of 2 s when the player uses a trade lane or looks
// through a nebula or asteroid field. Code:
// src/Freelancer/Client/Space/Environment/StarSphere.cpp, CStarSphere::Load.
#ifndef FL_FIX_STAR_ZONE_FADE_KEYS
#define FL_FIX_STAR_ZONE_FADE_KEYS FL_OPTIONAL_FIXES_DEFAULT
#endif

// NPC loot scan. Retail (CLootBehavior's scan) ends the whole scan at the first
// crate its pilot does not want or cannot take (a tractor-proof crate, a commodity for a pilot
// that wants only potions, a nanobot or battery crate for one that wants only commodities, a
// crate outside the pilot's scan_for_cargo list, an empty one), so every
// crate after it in the scanner's list is ignored; only a non-loot object or a crate another
// looter has claimed is skipped. The fix skips just the unwanted crate and goes on. For the
// player: NPCs with a tractor beam (patrols, traders, bounty hunters, scavengers) collect every
// wanted crate in scanner range, nearest first, where retail leaves a part of them floating
// whenever an unwanted crate (also a mission's tractor-proof loot) comes first in the list; the
// player loses more dropped loot to NPCs, and more NPCs break off to tractor after a fight.
// Code: src/Game/Common/AI/Behaviors/LootBehavior.cpp, CLootBehavior::AcquireLootTarget.
#ifndef FL_FIX_NPC_LOOT_SCAN
#define FL_FIX_NPC_LOOT_SCAN FL_OPTIONAL_FIXES_DEFAULT
#endif

// Turret aligned test. A turret joint with no limit (a range of 2 pi or more: the yaw joint of
// most heavy ship and station turrets) takes the shorter way round, but retail's "is the gun
// pointing at the target" test folds the angle difference above pi to pi - delta, which is
// negative and passes every "within angle" check (CEGun::CanSeeTargetObject, the lock timer of
// CEGun::Update). While the target and the turret's aim sit on
// opposite sides of the turret's rear seam (where the joint angle wraps from pi to -pi), the
// test says "aligned" for every error below 180 degrees, not only below the tolerance. The fix
// folds to 2 pi - delta, the real short-way error. For the player: an NPC turret with such a
// joint that has to swing round to follow a target crossing behind its mount no longer counts
// as pointing at it (the AI fire control asks with a tolerance of 3 degrees for guns, and for
// missiles with the wide cone angle, about 5.6 degrees, or the personality's missile launch cone
// angle) until its barrel is within the tolerance. The gun's own fire check (CEGun::CanFire,
// the muzzle cone MUZZLE_CONE_ANGLE of constants.ini, 40 degrees in the stock game) applies in
// both cases, so retail's early shots are those that fall inside that cone. The missile lock
// timer in CEGun::Update uses the same test and stops counting while the barrel is misaligned;
// it runs for every gun with a lock target, on the client for the player's own guns as well
// (whether a stock player turret has an unlimited joint is not known). Slightly less
// incoming fire from freighter, battleship and dreadnought turrets when the player circles
// behind them.
// Code: src/Game/Common/Equipment/EGun.cpp, CEGun::CJointChannel::AbsDelta.
#ifndef FL_FIX_TURRET_ALIGNED_TEST
#define FL_FIX_TURRET_ALIGNED_TEST FL_OPTIONAL_FIXES_DEFAULT
#endif

// Colour ramp weight of effect appearances. A "ramp of colour ramps" (outer keys by the effect's
// outer time, each key a colour ramp over the particle's age) blends its two neighbouring outer
// keys in retail with the particle's age instead of the position of the outer time between the
// keys, from the later key towards the earlier one, and without the key's interpolation mode
// (CRampColorRamp::EvalPacked; the sibling EvalRGB, used by the beam appearance, weights by the
// segment position with the mode's easing). The fix uses the eased segment weight from the
// earlier key to the later one, as EvalRGB does. Only a ramp
// with two or more outer keys and an outer time strictly between the first and the last differs.
// For the player: one stock effect, the engine glow of the Kusari battleship engine
// (gf_ku_largeengine03innerglow, used by the Kusari battleships: mission 9 and the docking
// battleships). From about 1% to 80% throttle each puff starts white and turns orange as it ages,
// whatever the throttle; with the fix every puff has one colour set by the throttle, orange at
// 0%, pale peach at half throttle, white from 81%. Other stock effects have one outer key and
// look the same. Code: src/Engine/Alchemy/Ramp.cpp, CRampColorRamp::EvalPacked.
#ifndef FL_FIX_FX_COLOR_RAMP_WEIGHT
#define FL_FIX_FX_COLOR_RAMP_WEIGHT FL_OPTIONAL_FIXES_DEFAULT
#endif

// Animated transform channel flags. CFXAnimatedTransform::UpdateChannelFlags decides per
// channel whether the transform is still the default; its loop counts the channel's outer keys
// but passes index 0 to GetKeyValue every time, so only the first key of each channel is
// examined and a channel whose first key is default is taken as default whatever its later keys
// say. The fix examines every key. For the player: four smoke-cone emitters of the Rheinland
// capital-ship engines (gf_rh_largeengine01..03; the engines of the Rheinland gunboat, cruiser
// and battleship) have a first key at the default and a second key that moves the emitter 10 m
// along its Z axis with the throttle. Retail keeps the emitter at the nozzle; with the fix it
// shifts from 0 m at idle by about 1.3 m at 25%, 4.3 m at 50% and 9.7 m at full throttle, so
// the smoke starts a little behind the ship at speed. Code: src/Engine/Alchemy/Ramp.cpp,
// CFXAnimatedTransform::UpdateChannelFlags.
#ifndef FL_FIX_FX_ANIMATED_TRANSFORM_KEYS
#define FL_FIX_FX_ANIMATED_TRANSFORM_KEYS FL_OPTIONAL_FIXES_DEFAULT
#endif

// Effect mesh name. The mesh appearance of the effects (FxMeshAppearance) asks the client's mesh
// factory for one mesh per particle and passes its MeshApp_MeshName; retail's factory
// (CFLFXMeshFactory::CreateMesh) never reads it and formats "fx\misc\%s.3db" with a null
// pointer, so every load is "fx\misc\(null).3db", fails, and the appearance shows nothing. The
// fix formats the name (at most 19 characters; a longer one fails as in retail). For the player:
// nothing in the stock game. Of the two stock effect files with a mesh appearance, gf_tlr_tube.ale
// (effect gf_TLR_tube, mesh TLRtube, fx\misc\tlrtube.3db: an animated energy tube 310 m across
// and 1257 m long) is registered in misc_ale.ini but used by no [Effect], and the asteroid ring
// of the main menu's volcano planet scene (intro_volcanoplanet.ale, meshes beryl_asteroid10, 30
// and 90) names files under fx\misc that do not exist. Data that uses gf_TLR_tube, or puts a mesh
// under fx\misc with the appearance's name, shows the mesh. Code:
// src/Freelancer/Client/Common/Graphics/FLFXMesh.cpp, CFLFXMeshFactory::CreateMesh.
#ifndef FL_FIX_FX_MESH_NAME
#define FL_FIX_FX_MESH_NAME FL_OPTIONAL_FIXES_DEFAULT
#endif

// NPC attack candidate that slides into a removed slot. When an NPC picks its target among
// several candidates (CTargetManager::SelectAttackCandidate), a player ship whose
// targeted-enemy count is above the clamp maximum is dropped from the candidate array by
// shifting the later candidates down one slot, and retail then steps the index forward
// without looking at the candidate that moved into the slot: it escapes both the
// clamp test and the minimum test. The fix examines it. Single player is unchanged (one player
// ship); the change shows only in multiplayer with several players, on the server, where the AI
// runs. For the player: when the player listed after an over-clamp player has 0 to 1 attackers
// (below the clamp minimum, default 2) he is picked outright, and when he has 3 or more (above
// the clamp maximum, default 2) he is dropped as well; retail leaves him in the pool in both
// cases, unexamined. Attackers spread slightly more evenly between the players. A player above
// the clamp maximum is dropped only while at least two candidates remain; when he is the only
// one left he is kept and the "kept" flag is set, in retail and with the fix. Retail
// applies the minimum test to the count of the player it has just dropped; when the clamp
// minimum is greater than the clamp maximum and that count lies between the two, it returns the
// entry now in the dropped player's slot (the candidate that slid in, or the dropped player
// himself when he was the last entry). The fix does not apply the minimum test to a dropped
// player. With the stock constants (minimum and maximum both 2) the two cannot differ.
// Code: src/Game/Common/AI/TargetManager.cpp, CTargetManager::SelectAttackCandidate.
#ifndef FL_FIX_NPC_ATTACK_CANDIDATE_SKIP
#define FL_FIX_NPC_ATTACK_CANDIDATE_SKIP FL_OPTIONAL_FIXES_DEFAULT
#endif

// Population exclusion sphere system. A random mission keeps random NPC population out of a
// 10000 m sphere around its target ships and its main battle once a player comes within 10000 m
// (CRmVignetteMachine). Retail stores only the sphere's centre and radius, so the sphere applies
// at those coordinates in every system. The fix stores the mission's system with the sphere and
// applies it only there; the spheres of story missions (Act_RandomPopSphere) keep applying in
// every system. For the player: in multiplayer, players in other systems near the coordinates of
// another player's running random mission get random NPC traffic again (retail: none within
// 10000 m, and spawn points there are rejected). In single player the difference is limited to
// the seconds between leaving the mission's system and the mission's failure. Code:
// src/Game/Content/SpaceSupport/SpacePop.cpp, SpacePopSpheresOfSystem and SphereMatches.
#ifndef FL_FIX_POP_SPHERE_SYSTEM
#define FL_FIX_POP_SPHERE_SYSTEM FL_OPTIONAL_FIXES_DEFAULT
#endif

// Vignette exclusion zones as mission zones. Retail makes every zone whose nickname contains
// "vignette" a lawful random mission zone (SystemZone::Parse), and so also the asteroid field
// exclusion zones of the vignettes (stock: 72 zones named *_vignetteN_exclusion, size 600, each
// on a destroy_vignette zone of vignette_type exclusion). The fix leaves out a zone that has an
// exclusion property flag or "exclusion" in its nickname. For the player: lawful random
// missions no longer pick these zones. 16 spots that the system files offer only for unlawful
// missions get no lawful missions any more, and 56 spots are no longer picked a second time
// with vignette type open, which put vignettes meant for open space into the asteroid field's
// hole. Code: src/Game/Content/Universe/SystemZoneEnumerator.cpp, SystemZone::Parse.
#ifndef FL_FIX_VIGNETTE_EXCLUSION_ZONES
#define FL_FIX_VIGNETTE_EXCLUSION_ZONES FL_OPTIONAL_FIXES_DEFAULT
#endif

// Nebula exclusion shell tint. An [Exclusion Zones] section of a nebula file may name a
// zone_shell mesh and an exclusion_tint for it. The original never gives the tint a value when
// the exclusion_tint line is missing, so the shell is drawn with whatever the memory holds; in
// practice that is black and the shell does not show. The decomp starts the tint at black. The
// fix starts it at white, the untinted shell. For the player: inside the exclusion zones of five
// stock nebulas (ku02_keiun, ku02_saiun, ku02_shiun in system Ku02; ku04_hiryo, ku04_hiyo in Ku04, Honshu)
// the dark pocket gets whitish, mottled shell wisps over the whole view, brighter in Honshu.
// Client only. Code: src/Freelancer/Client/Space/Environment/NebulaEffect.cpp, the zone shell
// created for an [Exclusion Zones] section.
#ifndef FL_FIX_NEBULA_SHELL_TINT
#define FL_FIX_NEBULA_SHELL_TINT FL_OPTIONAL_FIXES_DEFAULT
#endif

// Launcher one-shot sound. When launchers fire together, CClientEquippedObj::FireWeapons plays
// each shared one_shot_sound once, damped by the sound's attenuation times (count - 1) and
// placed at the mean of the first barrels, where the count adds up every launcher's projectiles
// per fire. A single launcher with two or more barrels therefore damps its own sound as if
// several launchers fired, and the place is off by the barrel count. The fix counts each
// launcher once. For the player: multi-barrel launchers with a one_shot_sound play it at full
// volume and at the launcher. Client only. Code:
// src/Freelancer/Client/Space/Objects/EquippedObj.cpp, OneShotSoundShare.
#ifndef FL_FIX_LAUNCHER_ONE_SHOT_SOUND
#define FL_FIX_LAUNCHER_ONE_SHOT_SOUND FL_OPTIONAL_FIXES_DEFAULT
#endif

// Launcher ammunition per barrel. A player's launcher whose projectile needs ammunition takes
// one round from the cargo per shot (CSrvLauncher::UseAmmo), however many barrels fire. The
// fix takes one round per projectile, the launcher's projectiles per fire. For the player:
// multi-barrel launchers use up their ammunition two or more times as fast; balance changes.
// Server only (in single player the local server). Code:
// src/Game/Server/Space/ServerEquip.cpp, CSrvLauncher::UseAmmo.
#ifndef FL_FIX_LAUNCHER_AMMO_PER_BARREL
#define FL_FIX_LAUNCHER_AMMO_PER_BARREL FL_OPTIONAL_FIXES_DEFAULT
#endif

// Blank faction name. The information window names a ship's faction after "Faction:"; the
// group fc_uk_grp (ships of no faction) has a blank name (string 197510), so the line ends after
// the label. The fix shows "None" (string 3022) for it. Client only. Code:
// src/Freelancer/Client/NeuroNet/NNHelp.cpp, FactionNameIDs.
#ifndef FL_FIX_BLANK_FACTION_NAME
#define FL_FIX_BLANK_FACTION_NAME FL_OPTIONAL_FIXES_DEFAULT
#endif

// Trade lane lights. When a lane ring's shield goes offline (the lane is disrupted) the client
// clears the ring's effects, its lights among them, and when the lane is restored it plays the
// lane effects again but never brings the lights back. The fix switches the ring's lights
// (CELightEquip) off while the lane is disrupted and on again when it is restored, in place of
// the clearing and the replay. For the player: the lights of a disrupted lane come back on.
// Client only. Code: src/Freelancer/Client/Space/Effects/TradeLaneRingRuntime.cpp,
// TradeLaneSolarLaneSwitch.
#ifndef FL_FIX_TRADE_LANE_LIGHTS
#define FL_FIX_TRADE_LANE_LIGHTS FL_OPTIONAL_FIXES_DEFAULT
#endif

// Waypoint names. A waypoint is an unvisited solar to the target view and the information
// window, so both call it "Unknown Object"; a mission waypoint is named "Waypoint" like the
// player's own; the information window prints "PLAYER WAYPOINT" and the waypoint's place in the
// list without a blank; for a random mission's waypoint it shows the route stop at the
// waypoint's index, often none. The fix treats waypoints as known, names a mission waypoint
// "Mission Waypoint" (string 1091), prints the waypoint's own number after a blank and shows the
// route's first numbered stop. Client only. Code:
// src/Freelancer/Client/Space/HUD/HUDTargetBase.cpp (HUDIsUnknownTarget, HUDWaypointNameIDs),
// src/Freelancer/Client/NeuroNet/NNHelp.cpp (InfoVisitFlags, FormatPlayerWaypointNumber,
// MissionWaypointStop).
#ifndef FL_FIX_WAYPOINT_NAMES
#define FL_FIX_WAYPOINT_NAMES FL_OPTIONAL_FIXES_DEFAULT
#endif

// Flash on every barrel. A launcher plays its flash_particle at barrel 0 only
// (CCliLauncherFX::PlayMuzzleFX). The fix plays it at every barrel. For the player:
// multi-barrel guns and launchers flash at each muzzle. Client only. Code:
// src/Freelancer/Client/Space/Effects/CliLauncher.cpp, CCliLauncherFX::PlayBarrelFlashes.
#ifndef FL_FIX_FLASH_EVERY_BARREL
#define FL_FIX_FLASH_EVERY_BARREL FL_OPTIONAL_FIXES_DEFAULT
#endif

// Dynamic solar infocards. The information window takes an object's infocard from its
// reputation vibe, which a solar a mission creates at run time (a story base) does not have, so
// it shows none. The fix gives such a solar the ids_info of its MissionCreatedSolars.ini section
// ([MissionCreatedSolar] by base, [MissionCreatedNonDockableSolar] by nickname), and every solar
// without an infocard its archetype's ids_info, or else the archetype's name. For the player:
// more solars show an infocard. Client only. Code: src/Freelancer/Client/NeuroNet/NNHelp.cpp,
// ObjectInfocard.
#ifndef FL_FIX_DYNAMIC_SOLAR_INFOCARDS
#define FL_FIX_DYNAMIC_SOLAR_INFOCARDS FL_OPTIONAL_FIXES_DEFAULT
#endif

// Shield capacity in the info card. A shield generator's info card gives max_capacity as its
// capacity, while the shield goes offline when its health falls to offline_threshold of it. The
// fix shows max_capacity less its offline_threshold part cut to whole points (at least 0). For
// the player: the capacity of every shield generator in the inventory and dealer windows is lower
// by the offline threshold's share. Client only. Code:
// src/Freelancer/Client/NeuroNet/Economy/DealerEquipStats.cpp, BuildShieldGenerator.
#ifndef FL_FIX_SHIELD_INFOCARD_CAPACITY
#define FL_FIX_SHIELD_INFOCARD_CAPACITY FL_OPTIONAL_FIXES_DEFAULT
#endif

// Third-person camera motion at any frame rate. The turn of the third-person camera is limited per
// frame by the ship's camera_angular_acceleration and camera_angular_slerp_multiplier (shiparch.ini),
// so the camera follows the ship faster at a higher frame rate. The fix scales both limits
// by 60 times the frame time. For the player: the camera sways as it does at 60 frames per
// second, less above 60 and more below. Client only. Code:
// src/Freelancer/Client/Space/Cameras/ThirdPersonCamera.cpp, CThirdPersonCamera::TurnAndPlace.
#ifndef FL_FIX_CAMERA_MOTION_FRAME_RATE
#define FL_FIX_CAMERA_MOTION_FRAME_RATE FL_OPTIONAL_FIXES_DEFAULT
#endif

// Lights of the player's ship. A light equipment is a light source (with lightsource_cone a spot
// light) only on the player's ship, which CCliLightEquipFX::Activate tests by comparing its host
// with GetPlayerObjRW; while the ship is created, when its lights are activated, GetPlayerObjRW
// does not answer it yet, so the test never holds. The fix recognises the ship by its id. For the
// player: the lights of the player's ship light what is near it. Client only. Code:
// src/Freelancer/Client/Space/Effects/ClientEquipFX.cpp, CCliLightEquipFX::Activate.
#ifndef FL_FIX_PLAYER_SHIP_LIGHTS
#define FL_FIX_PLAYER_SHIP_LIGHTS FL_OPTIONAL_FIXES_DEFAULT
#endif

// Near-ship update once per step; on by default. Each server step CStarSystem::UpdateNearShips
// lists every object within 10 km of a player's ship (once per player whose ship is that near)
// and every solar with queued dock requests (once per queued request), and updates each entry
// left after a de-duplication. With the macro at 1 (the default) every later copy of an object
// is removed, so each object is updated once per step. A build with
// /DFL_FIX_NEAR_SHIP_UPDATE_ONCE=0 has the original's timing: only the first later copy is
// removed, so an object listed three or four times is updated twice per step, five or six times
// three times. What a server owner gets by switching it off: objects near three or more
// players, and a docking solar with several queued dock requests near a player (in single
// player too: a busy station or planet), run everything their update advances (equipment such
// as the refire of guns, AI and other timers) two or more times as fast. Server only. Not
// affected by FL_OPTIONAL_FIXES_ALL. Code: src/Game/Server/Space/StarSystem.cpp,
// CStarSystem::UpdateNearShips.
#ifndef FL_FIX_NEAR_SHIP_UPDATE_ONCE
#define FL_FIX_NEAR_SHIP_UPDATE_ONCE 1
#endif
