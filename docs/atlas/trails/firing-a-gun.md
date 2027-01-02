---
title: Gunfire and damage processing
summary: Client input and FIREWEAPON packets initiate firing. Hit reports drive server damage calculations.
icon: gun
subjects: [equipment-and-weapons, projectiles-damage-and-shields, network-and-server]
---
The client draws the player's shots immediately. The server checks the request, simulates firing and notifies other players. When a client reports a hit, the server applies damage through [server object wrappers](#/tree/server-objects).

## Fire input latch

Key commands reach the in-flight camera as events. `USER_FIRE_WEAPONS` sets `s_HUDFireHeld` while the key is down and marks the change, unless the mouse shows the arrow cursor of the interface.

:::excerpt CHUDCamera::OnEvent
from: case USER_FIRE_WEAPONS:
to: break;
:::

## Active gun selection

[[CHUDCamera::Update]] checks the input flag each frame and calls [[FireHeldWeapons]] while the key is held. The first frame passes a null list, which selects all active launchers except countermeasure droppers. Later frames include only active guns with unguided ammunition, so holding the key does not exhaust the missile supply. With `[Controls] held_fire_launches_missiles = true` they also include the missile launchers.

:::excerpt FireHeldWeapons
from: if \(s_HUDFireChanged\)
to: firing->FireWeapons\(hardpointIDs
:::

## Client launcher requests

[[CClientEquippedObj::FireWeapons]] looks up each launcher's effect wrapper. [[FireLauncher]] calls `TryFire` with the aim point and records successful launcher IDs in [[FireWeaponInfo]]. [[CClientEquippedObj::FireWeapons]] sends a nonempty record through `IServer::FireWeapon`.

:::excerpt FireLauncher
:::

## Shared launcher checks

`TryFire` calls [[CELauncher::Fire]] in Common, which client and server both run. [[CELauncher::CanFire]] refuses a destroyed or disabled launcher, a refire delay that has not run out, missing power or ammunition, an active cloak and a ship in a trade lane; [[CEGun::CanFire]] adds the muzzle cone and cruise.

:::excerpt CELauncher::CanFire
from: if \(IsDestroyed\(\)\)
to: return FIRE_OK;
:::

## Firing effects

On `FIRE_OK` the wrapper plays the muzzle effect and draws the power. When the munition requires ammunition, it also removes one round per projectile from the inventory of the player's own ship. [[CCliGunFX::TryFire]] then launches the client's own projectiles for an unguided munition.

> **Original bugs, fixed in the decomp:** [CO-104](#/doc/docs/retail_bugs_fixed.md?section=co-104), [CB-142](#/doc/docs/retail_bugs_fixed.md?section=cb-142), [GA-132](#/doc/docs/retail_bugs_fixed.md?section=ga-132)
>
> Three bugs of guns and launchers:
>
> - **CO-104.** The barrels do not move, although 237 weapons of the stock game have an animation for it (`use_animation`).
> - **CB-142.** Only the first of several barrels shows a muzzle flash.
> - **GA-132.** A shot of a launcher with several barrels uses only one round of ammunition. `[Fixes] ammo_per_barrel = false` restores this.

:::excerpt CCliLauncherFX::TryFire
from: const FireResult result = launch->Fire
to: return true;
:::

## FIREWEAPON serialisation

In multiplayer, [[RemoteServer::IServerImpl::FireWeapon]] in remoteserver.dll creates and sends a [[CFireWeaponPacket]]. The encoder uses small, medium or full-size components for the aim point and omits the count byte for a single hardpoint.

:::excerpt CFireWeaponPacket::Encode
from: stream.PutHeader\(\);
to: return stream.FinishEncode
:::

## Ownership validation

RemoteClient.dll decodes the packet and calls [[Server::IServerImpl::FireWeapon]]. The server verifies that the sender owns the ship, ends any trade in progress and passes the hardpoint list to the ship.

:::excerpt Server::IServerImpl::FireWeapon
:::

## Server launcher execution

[[CSrvEqObj::FireWeapons]] looks up the server listener of each id. A client's shot goes through `FireUnchecked`, which counts ammunition and launches a guided munition; the guns that fired an unguided munition are collected for one notice to the other players.

:::excerpt CSrvEqObj::FireWeapons
from: CSrvLauncher\* const launcher = static_cast<CSrvLauncher\*>\(listener\);
to: launcher->FireForward\(sourceClient\);
:::

## Shot replication

[[CStarSystem::NotifyFireWeapon]] informs other players in the system who can see the shooter. Their clients call [[CClientEquippedObj::FireWeapons]] to draw the rounds locally.

:::excerpt CStarSystem::NotifyFireWeapon
from: FireWeaponInfo info;
to: g_ClientInterface->SendCommonFireWeapon
:::

## Client hit report

The client detects collisions for its own rounds. [[CClientBeamGameobj::ReportCollisionToServer]] reports the munition archetype, attacker, target object and component, and impact point.

:::excerpt CClientBeamGameobj::ReportCollisionToServer
from: SPMunitionCollisionInfo info;
to: SPMunitionCollision\(info
:::

## Server damage list

[[Server::IServerImpl::SPMunitionCollision]] checks the report through [[AntiCheat::AcceptMunitionCollision]]. [[CStarSystem::MunitionCollision]] converts an accepted report to a [[MunitionImpact]] and records the cause and source in a [[DamageList]]. The target adds the damage to this list and applies it.

:::excerpt CStarSystem::MunitionCollision
from: MunitionImpact impact;
to: target->ApplyDamageList\(damage\);
:::

## Damage distribution

[[CSrvEqObj::MunitionHit]] routes the munition's hull damage by the sub-object that was hit to the root, a group of the ship's parts or a piece of equipment. A hit on a shield goes to [[CSrvEqObj::MunitionHitShield]], the only place where the energy damage counts. [[CSrvEqObj::ApplyDamageList]] applies the entries, notifies the clients and destroys an object whose hit points are gone.

:::excerpt CSrvEqObj::MunitionHit
from: const Archetype::CMunitionArchetype\* const munition = hit.Munition;
to: DamageEquip\(equip, munition->HullDamage, damage\);
:::
