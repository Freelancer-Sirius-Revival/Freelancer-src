---
title: Ship and solar destruction, explosions and debris
summary: How the server decides that a ship, a collision group or a solar is destroyed, which fuses run before the end, what the explosion archetype does on server and client, which debris pieces it creates and how long they last, what loot drops, and how the debris differs from the original (CB-272, CO-075).
cover: media/ship-explosions-and-debris/cover.svg
schematic: media/ship-explosions-and-debris/schematic.svg
tags: [Ships, Effects, Modding]
audience:
  - modders
  - contributors
symbols:
  - CSrvEqObj::ApplyDamageList
  - CSrvEqObj::Destroy
  - CSrvEqObj::LightFuse
  - CSrvEqObj::Explode
  - CStarSystem::Explode
  - CSrvEqObj::DropLoot
  - CObserver::OnObjectDestroyed
  - IClientImpl::SendServerDestroyObject
  - CClientEquippedObj::Explode
  - CAction_Explode
  - CAction_Explode::Shatter
  - PickExplosionDebrisArch
  - CClientDebrisGameobj
  - Archetype::Explosion::Read
depends_on: [ship-anatomy]
pipeline_test: false
---

## Scope

This guide documents what happens when a ship, a collision group or a solar is destroyed: the server's decision, the fuses that run before the end, the explosion archetype on server and client, the debris pieces and their lifetime, the loot that drops and the packets the server sends. The Liberty Defender (`li_elite`) and the Liberty cruiser (`li_cruiser`) are the examples.

| Part | Code | Data | Section |
|---|---|---|---|
| Death decision on the server | [[CSrvEqObj::ApplyDamageList]], [[CSrvEqObj::Destroy]] | `hit_pts`, `fuse` of `shiparch.ini` and `solararch.ini` | [Hull at zero hit points](#/guide/ship-explosions-and-debris?section=hull-at-zero-hit-points) |
| Fuses | [[CSrvEqObj::LightFuse]], [[CServerFuse::Read]], [[CClientFuse::Read]] | `FX/fuse*.ini` | [Fuses](#/guide/ship-explosions-and-debris?section=fuses-on-server-and-client) |
| Blast damage and impulse | [[CSrvEqObj::Explode]], [[CStarSystem::Explode]] | `[Explosion] radius`, `hull_damage`, `energy_damage`, `impulse` | [Explosion damage](#/guide/ship-explosions-and-debris?section=explosion-damage-on-the-server) |
| Loot | [[CSrvEqObj::CollectDroppableEquip]], [[CSpaceSupport::PrepareLoot]], [[CSrvEqObj::DropLoot]] | `lootable`, `MISSIONS/lootprops.ini` | [Loot](#/guide/ship-explosions-and-debris?section=loot-dropped-on-death) |
| Packets | [[CObserver::OnObjectDestroyed]], [[IClientImpl::SendServerDestroyObject]], [[IClientImpl::SendServerBurnFuse]] | - | [DESTROYOBJECT](#/guide/ship-explosions-and-debris?section=destroyobject-and-the-client) |
| Client explosion | [[CClientEquippedObj::Explode]], [[CAction_Explode]] | `[Explosion]` of `FX/explosions.ini` | [Client explosion](#/guide/ship-explosions-and-debris?section=client-explosion-in-caction-explode) |
| Debris | [[CClientDebrisGameobj]], [[PickExplosionDebrisArch]] | `[Debris]` of `FX/explosions.ini` | [Debris pieces](#/guide/ship-explosions-and-debris?section=debris-pieces-and-their-lifetime) |

Two bugs of the original in this code are fixed. The `[impulse]` blasts of the fuses pushed no debris away ([CB-272](#/guide/ship-explosions-and-debris?section=cb-272-blasts-that-push-debris)). The weights of `debris_type` were read as integers, so 45 of the 47 stock explosions with `debris_type` entries gave their pieces the default debris record ([CO-075](#/guide/ship-explosions-and-debris?section=co-075-debris-type-weights-read-as-integers)).

The `[Damage]` keys `explosion_hull_falloff` and `energy_damage_drains_power` of [decomp_extended.ini](../ini/decomp_extended.md#damage) change the blast damage. `explosion_hull_falloff` is off by default, which differs from the original ([deviations](../deviations.md#defaults-that-differ-from-the-original)).

Weapon hits, shields and the damage to collision groups before they break are documented in [Hull and shield damage](#/guide/ship-anatomy?section=hull-and-shield-damage) and [Detachable collision groups](#/guide/ship-anatomy?section=detachable-collision-groups). [Multiplayer authority](#/guide/netcode-authority) documents which machine decides hits. How an effect nickname becomes particles is documented in [Alchemy effect lookup](#/guide/alchemy-effects?section=effect-lookup-from-ini-nickname-to-alchemy-effect).

## Death sequence

The server decides every death and every lost part. The client receives the result in packets and plays effects, explosions and debris. Debris pieces exist only on the client.

```mermaid
sequenceDiagram
  participant Dmg as ApplyDamageList (server)
  participant Des as CSrvEqObj::Destroy
  participant Fuse as Fuse (server)
  participant Sys as CStarSystem
  participant Obs as CObserver
  participant Cli as Client
  participant Exp as CAction_Explode
  Dmg->>Dmg: hull falls through fuse thresholds: light fuses
  Dmg->>Des: hull at 0, no death fuse burning
  opt NPC with a death conversation
    Des->>Fuse: light death_comm, return
    Fuse->>Des: destroy_root at the end
  end
  Des->>Obs: OnObjectDestroyed
  Obs->>Cli: DESTROYOBJECT (fuse)
  Des->>Sys: Explode: blast damage when radius > 0
  Des->>Sys: DropLoot
  Cli->>Cli: equipment and parts off, groups killed
  Cli->>Exp: CAction_Explode::Create
  Exp->>Exp: effects, innards, shatter into debris
  %% anchor Dmg -> CSrvEqObj::ApplyDamageList
  %% anchor Des -> CSrvEqObj::Destroy
  %% anchor Fuse -> CSrvEqObj::LightFuse
  %% anchor Sys -> CStarSystem::Explode
  %% anchor Obs -> CObserver::OnObjectDestroyed
  %% anchor Cli -> IClientImpl::SendServerDestroyObject
  %% anchor Exp -> CAction_Explode::Update
```

## Server: when an object is destroyed

### Hull at zero hit points

A hit builds a damage list. When the list sets the hull to 0 hit points or a collision group with `destroy_parent` dies, the list is marked as destroyed. [[CSrvEqObj::ApplyDamageList]] applies the entries, sends the list to the clients in `DAMAGEOBJECT` and then calls [[CSrvEqObj::Destroy]] with the kind `DESTROY_FUSE`, unless one of these holds:

- the object is invulnerable and the cause is a hit from the world: collision, gun, missile, mine, explosion or zone damage,
- a death fuse burns on the object and the cause is a hit from the world,
- the object is already destroyed,
- the object's weapons are offline (a static solar in multiplayer, see [Solars](#/guide/ship-explosions-and-debris?section=solars)).

:::excerpt CSrvEqObj::ApplyDamageList
from: A burning death fuse destroys the object itself later
to: Destroy\(DESTROY_FUSE, damage.InflictorID\);
caption: The destroy test after the damage entries are applied
:::

Damage from a fuse action has the cause `FUSE`, so a fuse's `[damage_root]` or `[destroy_root]` destroys the object also while a death fuse burns.

### Hit point fuses and death fuses

Each `fuse = <name>, <start>, <hit points>` line of a `[Ship]`, `[Solar]` or `[CollisionGroup]` section lights the named fuse when the hit points fall to or below the value, and unlights it when repairs raise them above it. [[CSrvEqObj::ApplyRootEntry]] and [[CSrvEqObj::ApplyGroupEntry]] test the thresholds before they store the new hit points. A fuse with `death_fuse = true` is a **death fuse**: while one burns, hits from the world destroy neither the object nor its collision groups.

The fighters of the stock game have no death fuse in `shiparch.ini`. Capital ships and many solars, for example docking rings (`fuse_docking_ring`), have one at 1 hit point, so the hull's fall to 0 lights it. The Liberty cruiser:

| `li_cruiser` line | Fuse | Effect |
|---|---|---|
| `fuse = li_cruiser_body_fuse, 0, 1` | death fuse, 5 s, or the length of a longer death conversation | The death sequence below. |
| `fuse = li_cruiser_burning_fuse01, 0, 10825` | 1/4 of 43,300 hit points | Fire effects. |
| `fuse = li_cruiser_burning_fuse02, 0, 5413` | 1/8 of the hit points | Fire effects. |
| `[CollisionGroup] Li_cruiser_nose_lod1`: `fuse = li_cruiser_body_fuse, 0, 1` | the same fuse | A destroyed nose starts the death sequence too. |

`li_cruiser_body_fuse` in `FX/fuse_li_cruiser.ini` runs for `lifetime = 5`. Its actions run at fractions of that time (`at_t`):

| `at_t` | Time | Actions |
|---|---|---|
| 0 | 0 s | Effects at `HpFX01` and `hpshield01`, and `[ignite_fuse] li_cruiser_engine2_fuse`. |
| 0.2 | 1 s | Sound effect `explosion_sfx_csx_sectional03`, explosion effect `gf_li_capexplosion03bigexplosion`, and `[ignite_fuse] li_cruiser_engines_fuse` at `fuse_t = 0.6`. |
| 0.3–0.99 | 1.5–4.95 s | Further explosion effects at hardpoints. |
| 0.99 | 4.95 s | `[destroy_group] Li_cruiser_nose_lod1`, `fate = debris`: the nose separates. |
| 1.0 | 5 s | `[destroy_root]`: [[CSrvEqObj::Destroy]]. |

The cruiser's `explosion_arch = explosion_instant` has `lifetime = 0`, `process = disappear` and no effect, so the client removes the hull in the frame in which `DESTROYOBJECT` arrives. Every visible part of the cruiser's death is in the fuse.

:::media media/ship-explosions-and-debris/cruiser_death_fuse.mp4
caption: The death fuse li_cruiser_body_fuse of a Liberty cruiser, lit by a test mission (Act_LightFuse) 1.3 s into the clip. Explosion effects run along the hull. 5 s after the light the hull disappears and the separated nose drifts on as a piece.
alt: A cruiser seen from the side 750 m away, fireballs along its hull, then only the front section and fading fire are left.
symbols: [CSrvEqObj::LightFuse, CSrvEqObj::Destroy]
recipe: tools/harnesses/fl_probe/scenarios/scene_explosion_cruiser.ini
:::

When [[CSrvEqObj::LightFuse]] lights the first fuse with a `[destroy_root]` action on an object, it sends the controller event `DEATH_FUSE_LIT`. When Content.dll answers with a longer lifetime, the fuse uses that lifetime.

### NPC death conversation

When [[CSrvEqObj::Destroy]] is called for the first time on an object that no player owns, with the kind `DESTROY_FUSE`, it sends `DEATH_FUSE_LIT`. [[CGcsCombatHandler::HandleMessage]] in Content.dll queues the ship's death conversation and returns its length. When the length is above 0, `Destroy` lights the fuse `death_comm` with that lifetime and returns without destroying the ship.

:::excerpt CSrvEqObj::Destroy
from: const float lifetime = AskDeathFuseLifetime\(\);
to: return false;
caption: An NPC killed with a death conversation gets the death_comm fuse.
:::

`death_comm` in `FX/fuse.ini` is a death fuse. Its `[tumble]` acts only on a ship without an AI. During the conversation the ship loses three random items of mounted equipment and two random collision groups as debris at random times, and `[destroy_root]` at `at_t = 1` destroys it. When the conversation has no length, for example because no comm is allowed, the ship is destroyed at once.

### Destroy and its order

The second call, or the first call for a player's ship or without a death conversation, destroys the object:

:::excerpt CSrvEqObj::Destroy
from: Csimple\(\)->SetHitPts\(0.0f\);
to: return true;
caption: OBJECT_DESTROYED to the controllers, DESTROYOBJECT to the clients, blast and loot
:::

1. The hull's hit points become 0.
2. The controllers receive `OBJECT_DESTROYED` with the kind, the killer and, for `DESTROY_FUSE`, the list of droppable equipment ([Loot](#/guide/ship-explosions-and-debris?section=loot-dropped-on-death)).
3. [[CStarSystem::OnObjectDestroyed]] ends trading of a player's ship, sends `SPACE_EXIT` to its player and calls [[CObserver::OnObjectDestroyed]] for every player in the system.
4. For `DESTROY_FUSE`, [[CSrvEqObj::Explode]] applies the blast and [[CSrvEqObj::DropLoot]] creates the loot. A player's ship in multiplayer drops no loot.

In multiplayer the death of a player's ship also sends the group message `PLAYER_DIED` to every player.

### Solars

[[CSrvSolar::Destroy]] runs the same code and then removes the solar from the system. A solar whose archetype is not destructible ignores hits on its hull. In multiplayer a static solar starts with its weapons offline, so [[CSrvEqObj::ApplyDamageList]] does not destroy it, and `[Damage] weapons_offline_recovery_time` (60 s) after its last damage the server repairs it to full. Its shield is off while the hull is at 0.

> **Original bug, fixed in the decomp:** [CO-105](../retail_bugs_fixed.md#co-105)
>
> The shield of such a solar comes back before the repair, or stays on if it was still up when the hull reached 0. Client and server both need the fix. No stock object with a limited hull has a shield.

## Fuses on server and client

The server and the client read the same files of `[Data] fuses` in `freelancer.ini`: `FX/fuse.ini` and 15 files for capital ships, Freeport 7 and other solars. Each keeps the first fuse of each name. See the [keys of fuses](../ini/client-world-fx-effects.md#5-fuses-data-fuses).

The server lights a fuse and sends `BURNFUSE` to every player whose client has the object ([[CStarSystem::BroadcastFuse]]). [[IClientImpl::SendServerBurnFuse]] lights the client's copy with [[CClientEquippedObj::LightFuse]]. The client does not test hit point thresholds during play. When it creates an object, [[EquippedObjScanFuseIgnitions]] lights each fuse whose threshold is at or above the object's current hit points, so an object that comes into view damaged shows its fire effects.

### Fuse actions on server and client

Each side runs only its own actions and skips the other sections.

| Section | Server | Client |
|---|---|---|
| `[destroy_root]` | [[CSrvEqObj::Destroy]] with `DESTROY_FUSE` | - |
| `[damage_root]` | Hull damage, cause `FUSE` | - |
| `[destroy_group]`, `[damage_group]` | A named or random collision group: `fate = debris` separates it, `fate = disappear` removes it | - |
| `[destroy_hp_attachment]`, `[damage_hp_attachment]` | Mounted equipment at a named or random hardpoint: `fate = debris` separates it, `fate = loot` detaches it in place as loot, `fate = disappear` removes it | - |
| `[dump_cargo]` | Ejects the cargo as loot | - |
| `[tumble]`, `[make_invincible]` | Random turn and throttle input, invulnerability on or off | - |
| `[ignite_fuse]` | Lights another fuse, which sends its own `BURNFUSE` | Loads the other fuse |
| `[impulse]` | A blast through [[CStarSystem::Explode]] with `radius`, `force` and `damage` | Pushes client debris within `radius`, with `force` times `[Effects] fuse_impulse_scale` (0.1) |
| `[start_effect]`, `[start_cam_particles]` | - | Starts an effect at a hardpoint or at the camera |
| `[start_explosion]` | - | Starts an `[Explosion]` with `process = none` at a hardpoint ([[CStartExplosionAction::Trigger]]) |

The clients see the results of server actions through `DAMAGEOBJECT` and `DESTROYOBJECT`.

### CB-272: blasts that push debris

An `[impulse]` action is a blast at a hardpoint that pushes the debris around it away. The stock game has them in the fuses of the Liberty cruiser, dreadnought and battleship, of the Osiris, of the dome of Freeport 7 and of a burning transport in mission 2. One of the four of the dreadnought:

```ini
[impulse]
at_t = 0.050000
hardpoint = HpFX02
pos_offset = 0, 0, 0
radius = 45
force = 200000
damage = 0
```

> **Original bug, fixed in the decomp:** [CB-272](../retail_bugs_fixed.md#cb-272)
>
> A lit fuse is a copy of the loaded one. The copy of an `[impulse]` action does not take over the values of the file, so its radius and force are 0 and it pushes nothing. The hull plates that `[destroy_group]` separates stay beside the hull.

**In the decomp.** [[CClientImpulseAction::CopyArchProperties]] copies the values. [[CClientImpulseAction::PushNearbyDebris]] pushes each debris piece within `radius`. The push falls from full force at the hardpoint to 0 at the radius:

:::excerpt CClientImpulseAction::PushAway
caption: Direction and strength of the push for one debris piece
:::

The full force of the files throws light parts out of view at once. `[Effects] fuse_impulse_scale` of [decomp_extended.ini](../ini/decomp_extended.md#effects) therefore reduces it to a tenth by default. 1 is the full force, 0 turns the blasts off as in the original.

:::media media/ship-explosions-and-debris/fuse_blast_plates.webp
caption: Hull plates of an exploding Liberty dreadnought at half speed, in the original (left) and in the decomp (right).
alt: A Liberty dreadnought breaking apart above a planet, as a loop. On the left no hull plate leaves the hull, on the right plates fly off below, above and to the left.
symbols: [CClientImpulseAction::PushNearbyDebris]
:::

## Explosion damage on the server

[[CSrvEqObj::Explode]] reads the `explosion_arch` of the destroyed object. It applies a blast only when `radius` is above 0.0001 and `impulse`, `hull_damage` or `energy_damage` is above 0.0001.

:::excerpt CSrvGameObject::SetOffExplosion
caption: Blast conditions and the explosion event of a destroyed object
:::

In the stock data only 7 explosions have `radius` and `hull_damage`: the mines `explosion_large_mine`, `explosion_large_mine2`, `explosion_large_mine3` and `explosion_nomad_mine`, and the oxygen tanks `explosion_oxygen`, `explosion_oxygen2` and `explosion_oxygen_bw09`. All seven are `explosion_arch` values of `Solar/asteroidarch.ini`. No ship or solar archetype of the stock game damages its surroundings when it is destroyed.

[[CStarSystem::Explode]] collects up to 60 object parts within `radius`, leaves out parts of the exploding object's own collision group and damages each other object once with [[CSrvEqObj::ExplosionHit]]. When the server's startup settings turn off damage between players, a blast that a player's object causes does not damage another player's object. Then it pushes each object in range that no player owns by `impulse`, away from the blast point, once for each of its parts in range.

> **Original bug, fixed in the decomp:** [CO-041](../retail_bugs_fixed.md#co-041)
>
> An explosion that reaches a planet or sun does not hit it, except near the centre of the system. Planets and suns take no damage, but a mission can react to the hit.

The damage falls off in three bands. `d` is the distance from the blast point to the target's centre and `r` the target's radius:

| `d² - r²` below | Share of `hull_damage` and `energy_damage` |
|---|---|
| `radius²` / 9 | 3/3 |
| 4 × `radius²` / 9 | 2/3 |
| `radius²` | 1/3 |
| beyond | none |

:::excerpt GetExplosionBandAt
caption: The distance band of each target
:::

[[CSrvEqObj::ExplosionHit]] tests the shields first. When the target has a working shield, only the shield takes damage, `hull_damage × HULL_DAMAGE_FACTOR + energy_damage` times the band share, and hull, equipment and power take none. Otherwise the hull, each mounted item and each collision group take `hull_damage` and the power takes `energy_damage`, each times its band share and its `explosion_resistance`. The [`[Explosion]` key table](../ini/archetypes-and-equipment.md#explosion-equipment-solar-ship-and-explosion-files) lists every key.

| Setting | Default | Effect |
|---|---|---|
| `[Damage] explosion_hull_falloff` | false | false: every object the blast reaches takes the full hull damage, and shields, equipment and power keep the falloff. true: hull damage falls off by band, as in the original. |
| `[Damage] energy_damage_drains_power` | true | false: `energy_damage` does not drain power. |

## Loot dropped on death

[[CSrvEqObj::CollectDroppableEquip]] lists every intact item of the destroyed object whose archetype is `lootable` and has a good, including cargo and excluding cargo pods. `OBJECT_DESTROYED` passes the list to Content.dll, which changes it in place:

1. [[CSpaceSupport::OnObjectDestroyed]] clears the list of a ship when the attacker with the most damage is not a player, so such a ship drops nothing.
2. [[CSpaceSupport::PrepareLoot]] sets the count of each item from its `[mLootProps]` record in `MISSIONS/lootprops.ini` and adds `[PhantomLoot]` items by the ship's reputation rank ([loot properties](../ini/ai-and-encounters.md#7-loot-missionslootpropsini)). `[Loot] phantom_loot_excludes_nomads` in `decomp_extended.ini` (default true) excludes Nomad ships from phantom loot.

[[CSrvEqObj::DropLoot]] then builds crates with [[CSrvEqObj::BuildLoot]] and creates them with [[CStarSystem::CreateLoot]]:

- Each item makes crates of `units_per_container` units with the item's `loot_appearance`, at most six crates per item unless it is a mission item. `DropLoot` starts no further item once six crates exist.
- A crate starts at the centre of the item's mount, or at the ship's position for an item without one. It moves with the ship's velocity plus a random push of up to 30 m/s in a random direction and spins at random.

Equipment that a fuse destroys with `fate = loot` and the cargo of `[dump_cargo]` drop by their fuse action, independently of this list.

## DESTROYOBJECT and the client

[[CObserver::OnObjectDestroyed]] sends `DESTROYOBJECT` with the object ID and the kind to a player when the player's client has the object, when the object belongs to that player, or when it is a solar other than a waypoint. Objects out of view need no packet, because the server sends `DESTROYOBJECT` with the kind "vanish" when an object leaves view ([view distances](#/guide/netcode-ship-updates?section=view-distances-in-shouldbevisible)). No other packet announces an explosion of a ship or solar.

| Kind | Value | Sent for | Client |
|---|---|---|---|
| `DESTROY_VANISH` | 0 | an object out of view, mission `Act_Destroy ... SILENT` | [[CClientGameobj::Destroy]] removes the object. |
| `DESTROY_FUSE` | 1 | hull at 0 hit points, `[destroy_root]`, mission `Act_Destroy ... EXPLODE` | The object explodes. |
| `DESTROY_TRACTORED` | 2 | loot pulled into a cargo hold | The loot object is removed by its own handler. |

:::excerpt IClientImpl::SendServerDestroyObject
from: if \(IsPlayerShipID\(info.ObjectID\)\)
to: go->Destroy\(\(DestroyType\)destroyType\);
caption: The player's ship arms the death camera. Every object explodes or vanishes.
:::

For the player's ship [[CSpaceApp::ArmDeathCamera]] switches to the death camera and takes flight control from the player. Every exploding object, the player's ship included, runs the same explosion.

## Client explosion in CAction_Explode

[[CClientGameobj::Destroy]] with `DESTROY_FUSE` calls `Explode`. [[CClientEquippedObj::Explode]], the version of ships and solars, removes the attachments first:

1. Every mounted item except shields separates from the object, so guns and turrets fly off as debris with their equipment's `debris_type` (`debris_normal` for the Liberty guns). They start no `separation_explosion`.
2. Every collision group that is still attached is destroyed with the fate `DESTROYED`. For a group with `separable = true` [[ArchGroup::Destroy]] attaches its `dmg_obj` cap. The part stays in the model, so a shatter below turns it into a piece when it is among the first `num_child_pieces` parts.
3. [[CClientGameobj::Explode]] clears the object's effects and starts [[CAction_Explode]] at the object's position. Without an `explosion_arch` it removes the object.

:::excerpt CClientEquippedObj::Explode
from: EquipTraverser walk;
to: CClientGameobj::Explode\(pos\);
caption: Equipment separates and collision groups are killed before the explosion starts.
:::

### Explosion lifetime and process

[[CAction_Explode::Create]] draws the action's lifetime between the two values of `lifetime` and runs the first update with 0 s. Every update starts the effects whose delay is reached ([effect delay](#/guide/alchemy-effects?section=effect-delay-in-caction-explode)). An effect plays its `vis_effect`, its `snd_effect` and its `lgt_effect`, so the explosion's sound and light are those of its `[Effect]` entries. `[Explosion]` has no sound key.

In the update in which the lifetime runs out, `process` decides what happens to the object:

| `process` | Object |
|---|---|
| `none` | stays |
| `disappear` (default) | is removed |
| `shatter` | is removed after [[CAction_Explode::Shatter]] has turned its parts into debris |

:::excerpt CAction_Explode::Update
from: if \(!LifetimeEndedThisTick\(\)\)
to: Shatter\(\);
caption: The process runs in the update in which the lifetime ends.
:::

Stock `explosions.ini` has 22 explosions with `process = shatter`, 36 with `disappear` and 12 with `none`.

### Shatter into pieces

[[CAction_Explode::CollectChildPieces]] walks the model's part tree and detaches each part other than the root, up to `num_child_pieces`. It removes the parts beyond that number. [[CAction_Explode::Shatter]] gives each piece a debris record from `debris_type` ([[PickExplosionDebrisArch]]), a sphere body of 200 kg per metre of radius when it has no body, and a push away from the object's centre:

:::excerpt CAction_Explode::Shatter
from: const float debrisImpulse = m_Arch->DebrisImpulse;
to: PhySys::AddToAngularVelocityOS
caption: Each piece leaves with the object's velocity plus debris_impulse away from the centre and a random part up to a quarter of it.
:::

### Innards debris

With `innards_debris_num` above 0, [[CAction_Explode::SpawnInnardsDebris]] creates that many objects at `innards_debris_start_time`. Each is a random `[Simple]` of the `innards_debris_object` list, placed at a random point within `innards_debris_radius` (the object's radius when 0) and thrown outwards at up to twice `debris_impulse`. 22 stock explosions use innards, among them those of stations, weapon platforms, pods and `explosion_cap_ship1`. `explosion_docking_ring` creates 15 pieces.

### Client impulse and HUD flash

When the explosion has an `impulse`, [[CAction_Explode::Create]] pushes the player's ship, unless it is the exploding object, and every debris piece and dynamic asteroid whose centre is within `radius`. When it has `hull_damage` or `energy_damage` and the player's ship is within `radius` of the blast, the HUD damage indicator flashes towards the blast. The damage itself is applied by the server.

## Debris pieces and their lifetime

[[CClientDebrisGameobj]] is the client object of a debris piece. The `[Debris]` records are in `FX/explosions.ini` ([key table](../ini/client-audio-misc.md#6-debris-debris)). [[CClientDebrisGameobj::Init]] draws the piece's lifetime between the two values of `lifetime`, attaches the `trail` effect along the velocity and sets the damping from `linear_drag` and `angular_drag`. `rotation_inertia`, which two stock records set, is not a key of `[Debris]`.

| `death_method` | End of the lifetime |
|---|---|
| `exploding` | `explosion` runs on the piece ([[CClientDebrisGameobj::Explode]]). Every explosion that a stock `[Debris]` record names has `process = disappear`, which removes the piece. |
| `vanishing` (default) | The piece is removed. After a draw pass has found the piece outside the view or beyond its LOD distance ([[CClientDebrisGameobj::PickLOD]]), [[CClientDebrisGameobj::Update]] also removes it as soon as its remaining time is below the difference of the two `lifetime` values. |

:::excerpt CClientDebrisGameobj::Update
from: const DebrisDeathMethod method = m_DeathMethod;
to: MarkForRemoval\(true\);
caption: The lifetime countdown of a debris piece
:::

The **default debris record** ([[GetDefaultDebrisArch]]) is used when a name is unknown or no `debris_type` entry is drawn. It has `death_method = vanishing`, a lifetime between 0 s and the largest float, no trail, no explosion and no drag. A piece with this record therefore stays until it has left the view once and is removed in the next update.

### Pieces of a living ship

A collision group or mounted item that separates while the object is alive ([part separation](#/guide/ship-anatomy?section=detachable-collision-groups)) becomes a piece through [[CClientEquippedObj::SpawnPartDebris]]: its own `debris_type` names the record directly, without a weight. Its `separation_explosion` starts on the piece, placed at the position of the ship, not of the piece. The Defender's wings use `separation_explosion = explosion_small_ship_breakoff` (`process = none`, one effect) and the guns `sever_debris`, an explosion whose only effect is a sound.

### Liberty Defender: one explosion

`li_elite` has `explosion_arch = explosion_li_elite`:

```ini
[explosion]
nickname = explosion_li_elite
lifetime = 0.000000, 0.150000
process = shatter
num_child_pieces = 20
debris_type = debris_small_ship, 0.330000
debris_type = debris_small_ship_short, 0.330000
debris_type = debris_small_ship_long, 0.330000
innards_debris_start_time = 0.100000
debris_impulse = 10000
effect = explosion_li_elite, 0.000000
```

| Step | Result |
|---|---|
| Server blast | None: no `radius`. |
| Effect at 0 s | `[Effect] explosion_li_elite`: particles `gf_explosion_li_ship02`, sound `med_explosion1`, light `elite_flash_to_red`. |
| Mounted equipment | Each gun, the thruster and the other external items fly off with their own `debris_type`. |
| Shatter after 0–0.15 s | Up to 20 model parts, the wings and spoiler included, fly off with `debris_impulse = 10000`. |
| Debris records of the parts | One of the three listed records at random, each with the same weight. All three explode at the end. `debris_small_ship` (0.1 to 5 s) and `debris_small_ship_long` (4 to 7 s) trail fire, `debris_small_ship_short` (0.1 to 0.5 s) does not. |
| Innards | None: no `innards_debris_num`. |

:::media media/ship-explosions-and-debris/elite_explosion.mp4
caption: A Liberty Navy Defender explodes 57 m from a fixed camera, with stock data. Some of the model parts trail fire, and each explodes at the end of its lifetime. 3 s after the explosion the camera turns away for 1 s.
alt: A Defender beside a station breaks apart in a white and orange fireball, pieces fly outwards with trails of fire and explode, the view turns away and back.
symbols: [CAction_Explode::Shatter, CClientDebrisGameobj::Update]
recipe: tools/harnesses/fl_probe/scenarios/scene_explosion_elite.ini
:::

## CO-075: debris_type weights read as integers

> **Original bug, fixed in the decomp:** [CO-075](../retail_bugs_fixed.md#co-075)
>
> The second value of `debris_type` is read as an integer, so a weight below 1 becomes 0. 45 of the 47 explosions in stock `explosions.ini` with `debris_type` entries use weights such as `0.33`, among them every fighter, freighter, elite, pod and station explosion. Their pieces get the default record: no trail, no explosion at the end, and they disappear as soon as the player looks away.

**In the decomp.** [[Archetype::Explosion::Read]] reads the weight as written. [[PickExplosionDebrisArch]] draws a number in [0, 1) for each piece and takes the first entry at which the running sum of the weights exceeds it. If the sum of the weights is below 1, the rest of the draws gives the default record.

:::excerpt PickExplosionDebrisArch
caption: The draw over the debris_type weights
:::

:::media media/ship-explosions-and-debris/co075_pair.png
caption: The same explosion of a Defender in the original (left) and in the decomp (right). Two of the pieces on the right trail fire.
alt: Two views of the same explosion. On the right, trails of fire behind two fragments at the left edge of the fireball.
symbols: [Archetype::Explosion::Read, PickExplosionDebrisArch]
recipe: tools/harnesses/fl_probe/scenarios/scene_explosion_elite.ini
:::

The `debris_type` keys of `[CollisionGroup]` and of equipment name one record without a weight.

## Changing an explosion

| Goal | File | Section and key |
|---|---|---|
| Another explosion for one ship or solar | `SHIPS/shiparch.ini`, `SOLAR/solararch.ini` | `explosion_arch` |
| Other particles, sound or light | `FX/effects_explosion.ini` | `[Effect]` named by `[Explosion] effect`: `vis_effect`, `snd_effect`, `lgt_effect` |
| More or fewer pieces, stronger throw | `FX/explosions.ini` | `[Explosion] num_child_pieces`, `debris_impulse`, `process = shatter` |
| Piece lifetime, trail, end explosion | `FX/explosions.ini` | `[Debris] lifetime`, `trail`, `death_method`, `explosion`, with weights that add up to 1 in `[Explosion] debris_type` |
| Damage to nearby objects | `FX/explosions.ini` | `[Explosion] radius`, `hull_damage`, `energy_damage`, `impulse` |
| Effects before the end, separation of parts | `FX/fuse*.ini`, `SHIPS/shiparch.ini` | a death fuse with `[start_effect]`, `[destroy_group]` and `[destroy_root]`, lit by `fuse = <name>, 0, 1` |
| Wing break-off | `SHIPS/shiparch.ini` | `[CollisionGroup] debris_type`, `separation_explosion`, `parent_impulse`, `child_impulse` |
| Loot | `MISSIONS/lootprops.ini`, equipment files | `[mLootProps] drop_properties`, `lootable`, `units_per_container` |

In multiplayer the server's files decide loot, the server actions of fuses, the separation of parts and blast damage (`explosion_arch`, `radius`, `impulse`, `hull_damage` and `energy_damage`). Each client shows effects, sounds and debris from its own files.
