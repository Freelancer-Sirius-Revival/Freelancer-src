# EquippedObj: client equipment FX

Each ship or solar on the client has a list of `CClientEquip` wrappers, one per equipment item (`+0xb8`, count at `+0xbc`). The game object is `CClientGameobj` (`src/Freelancer/Client/Space/Objects/GameObj.h`, `src/Freelancer/Client/Space/Objects/GameObj.cpp`; `Client\Space\EquippedObj.cpp` in the original). The wrappers handle equipment events (firing, a hit, switching on), are updated every frame, and play sounds, lights and particles. This page documents the wrapper factory, the wrapper classes and the firing chain.

Decomp files, under `src/Freelancer/Client/Space/`:

- `Effects/ClientEquipFX.{h,cpp}`: factory, cleanup, rebuild.
- `Objects/GameObj.h`, `Objects/GameObj.cpp`: list initialisation.
- `Objects/EquippedObj.cpp`: equipment messages.
- `Effects/CliLauncher.*`: firing, activation, explosion.
- `Effects/CliTractorBeam.cpp`.

## Structure

- The object stores a `CEqObj*` (`+0x10`) and accepts equipment only if `(ObjectClass & 0x103) == 0x103`. A list node is `{Next, Prev, Wrapper*}`.
- A wrapper is a descendant of `CClientEquip`. Slot 0 is the notification (`INotify`), slot 1 is the deleting destructor, and slot 2 is `bool Update(float)`. On each update, the object calls slot 2 on every wrapper. If a wrapper returns `false`, the object destroys it and unlinks the node. In the decomp the base is `CClientEquip : INotify`, the list is a `std::list<CClientEquip*>`, and the per-type tables are ordinary virtual overrides.
- **Rebuild** (`CClientGameobj::RebuildEquipFX`) does these steps:
  1. Clear the list.
  2. Walk all equipment of the ship and call `CClientGameobj::CreateEquipFX(id)` for each piece.
  3. Scan the fuse ignitions (`CFuse::Load` of prototypes through `ClientFuseDB`).
  4. Resolve the explosion archetype (`EquippedObjResolveExplosion`, vtable offset `+0x170` of the object).

  The ship and solar `IObjRW` loaders call it, and so does `SpawnPlayerShip` (slot 92 of the game object) before the player observer is installed.

## Equipment type and wrapper

The factory chooses the class by the `CEquip` type mask (`EEquipType`):

| Type | Value | Decomp class | Size |
|---|---:|---|---:|
| Light | `0x1` | `CCliLightEquipFX` | `0x20` |
| AttachedFX | `0x2` | `CCliAttachedFXEquipFX` | `0x20` |
| MineDropper | `0x20` | `CCliMineDropperFX` | `0x40` |
| CmDropper | `0x40` | `CCliCmDropperFX` | `0x40` |
| Gun | `0x80` | `CCliGunFX` | `0x44` |
| Shield | `0x100` | `CCliShieldEquipFX` | `0x18` |
| ShieldGenerator | `0x200` | `CCliShieldGenEquipFX` | `0x10` |
| Thruster | `0x400` | `CCliThrusterEquipFX` | `0x20` |
| CloakingDevice | `0x1000` | `CCliCloakEquipFX` | `0x10` |
| Engine | `0x20000` | `CCliEngineEquipFX` | `0x60` |
| Tractor | `0x100000` | `CCliTractorEquipFX` | `0x38` |
| RepairDroid | `0x200000` | `CCliRepairDroidEquipFX` | `0x20` |
| InternalFX | `0x400000` | `CCliInternalFXEquipFX` | `0x14` |
| TradeLane | `0x800000` | `CCliTradeLaneEquipFX` | `0x34` |

The weapon family (`CCliLauncherFX`, 0x40, the common base of mines, countermeasures and guns) has its own slots 3–5: `TryFire`, `FireBarrelAim` and `FireDirect`. Their only external caller is the firing dispatcher `CClientEquippedObj::FireWeapons`, which then plays the common "single" sounds once. The gun is `0x44`. At `+0x40` it holds the turret voice, which no destructor frees.

Besides weapons, the shield wrapper (`CCliShieldEquipFX`, `0x18`) is the only one with slots of its own: recharge, removal on collapse (the `collapse` and `rebuilt` sounds of the generator), collision, and munition hit. The hit slots of the object send a hit on the shield subobject (`SubObjectID::IsShieldEquipID`, type `0x100`) to it.

The trade lane wrapper holds two `AnimDB::VChannel`s. They are registered every frame and rotate the `TLR_Left` and `TLR_Right` joints by the rotation angle.

## Lights

Equipment lights are part of the common effects hierarchy (`CEffectBase`), use the shared batch of screen quads, and are drawn by their own class `CCliEquipLight` (effect bucket `0x2e`). The decomp has no separate light driver. The `Light` wrapper handles the events `0xa`, `0xb` and `0xc`, and a separate call activates it.

## Firing chain

1. `CClientEquippedObj::FireWeapons` (the dispatcher; it walks the same `+0xb8` list).
2. `TryFire` or `FireDirect` of the socket.
3. `CCliLauncherFX::FireProjectiles`.
4. The client projectile game object (`CClientMunitionGameobj`, `CClientBeamGameobj` or `CClientProjectileGameobj`).
5. Effect activation (`CClientBeamGameobj::ActivateEffects`).
6. `CBeamEffect::Start`.

On the client, `CClientEquippedObj::ShipHandleEquipUpdate` calls `CClientEquippedObj::ShipPreprocessEquipUpdate`, which dispatches to `CClientEquippedObj::HandleEquipMsg` (`0x18` for fire and `0x19` for equipment activation). The server side is `IServerImpl::FireWeapon`.

## Known gaps

- When the player's ship fires a munition that requires ammo, the client removes the rounds of one shot from the player's inventory (`CCliLauncherFX::TryFire`, through `RemovePlayerEquip` in `Core/Player.cpp`).
- Function comments in `ClientEquipFX.cpp`, `CliLauncher.cpp`, `GameObj.cpp` and `EquippedObj.cpp` document remaining differences from the original. See [fixed bugs](../retail_bugs_fixed.md) and [kept bugs](../retail_bugs_kept.md).
