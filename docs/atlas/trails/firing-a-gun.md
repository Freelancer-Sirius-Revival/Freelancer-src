---
title: Gunfire and damage processing
summary: Client input and FIREWEAPON packets initiate firing. Hit reports drive server damage calculations.
icon: gun
subjects: [equipment-and-weapons, projectiles-damage-and-shields, network-and-server]
---
The client fires its own guns at once and draws the shots; the server checks the request, fires the same launchers, tells the other players, and applies the damage when a client reports a hit. The server applies the damage on the wrappers of the [server object tree](#/tree/server-objects).

## Fire input latch

Key commands reach the in-flight camera as events. `USER_FIRE_WEAPONS` sets `s_HUDFireHeld` while the key is down and marks the change, unless the mouse shows the arrow cursor of the interface.

:::excerpt CHUDCamera::OnEvent
from: case USER_FIRE_WEAPONS:
to: break;
:::

## Active gun selection

[[CHUDCamera::Update]] fires while the latch is up. The first frame after the key changes fires every active launcher (a null list); later frames build a list of the active guns whose munition has no seeker, so holding the key does not empty the missile racks.

:::excerpt CHUDCamera::Update
from: if \(s_HUDFireChanged != 0\)
to: firing->FireWeapons\(hardpointIDs
:::

## Client launcher requests

[[CClientEquippedObj::FireWeapons]] finds the effect wrapper of each requested launcher. With an aim point the wrapper's `TryFire` decides; each launcher that fires adds its id to the [[FireWeaponInfo]] record, which goes to the server through `IServer::FireWeapon` when it is not empty.

:::excerpt CClientEquippedObj::FireWeapons
from: CELauncher\* const launch = CELauncher::Cast\(launcher->GetEquip\(\)\);
to: info.Hardpoints.insert
:::

## Shared launcher checks

`TryFire` calls [[CELauncher::Fire]] in Common, which client and server both run. [[CELauncher::CanFire]] refuses a destroyed or disabled launcher, a refire delay that has not run out, missing power or ammunition, an active cloak and a ship in a trade lane; [[CEGun::CanFire]] adds the muzzle cone and cruise.

:::excerpt CELauncher::CanFire
from: if \(IsDestroyed\(\)\)
to: return FIRE_OK;
:::

## Firing effects

On `FIRE_OK` the wrapper plays the muzzle effect, takes the energy and, for the player's own ship, one round of ammunition out of the inventory. [[CCliGunFX::TryFire]] then launches the client's own projectiles for an unguided munition.

:::excerpt CCliLauncherFX::TryFire
from: FireResult const result = launch->Fire
to: return 1;
:::

## FIREWEAPON serialization

In multiplayer `IServer` is the remote stub of RemoteServer.dll: its [[RemoteServer::IServerImpl::FireWeapon]] allocates a [[CFireWeaponPacket]] and pushes it to the server. The encoder packs the aim point into small, medium or full-size components and drops the count byte for a single hardpoint.

:::excerpt CFireWeaponPacket::Encode
from: stream.PutHeader\(\);
to: return stream.FinishEncodeSuccess
:::

## Ownership validation

On the server the packet handler of the RemoteClient module decodes the packet and calls the server's [[Server::IServerImpl::FireWeapon]]. It accepts only a ship that belongs to the sender, ends a trade in progress and hands the hardpoint list to the server object.

:::excerpt Server::IServerImpl::FireWeapon
:::

## Server launcher execution

[[CSrvEqObj::FireWeapons]] looks up the server listener of each id. A client's shot goes through `FireUnchecked`, which counts ammunition and launches a guided munition; the guns that fired an unguided munition are collected for one notice to the other players.

:::excerpt CSrvEqObj::FireWeapons
from: CSrvLauncher\* const launcher = static_cast<CSrvLauncher\*>\(listener\);
to: launcher->FireForward\(sourceClient\);
:::

## Shot replication

[[CStarSystem::NotifyFireWeapon]] sends the record to every player of the system who can see the shooter, except the one who fired. Their clients run [[CClientEquippedObj::FireWeapons]] in its branch for another player's shot and draw the rounds themselves.

:::excerpt CStarSystem::NotifyFireWeapon
from: FireWeaponInfo info;
to: g_ClientInterface->SendCommonFireWeapon
:::

## Client hit report

Collision of rounds is computed on the client. When a round of the player's own ship hits something, [[CClientBeamGameobj::ReportCollisionToServer]] sends the munition archetype, the attacker, the object and sub-object that were hit and the hit point.

:::excerpt CClientBeamGameobj::ReportCollisionToServer
from: SPMunitionCollisionInfo info;
to: SPMunitionCollision\(info
:::

## Server damage list

[[Server::IServerImpl::SPMunitionCollision]] passes the report through [[AntiCheat::AcceptMunitionCollision]]. [[CStarSystem::MunitionCollision]] then turns it into a [[MunitionImpact]], sets the cause and the inflictor of a [[DamageList]] and lets the target fill and apply it.

:::excerpt CStarSystem::MunitionCollision
from: MunitionImpact impact;
to: target->ApplyDamageList\(damage\);
:::

## Damage distribution

[[CSrvEqObj::MunitionHit]] routes the munition's hull damage by the sub-object that was hit: the root, a group of the ship's parts, or a piece of equipment. A shield takes the whole hit through [[CSrvEqObj::MunitionHitShield]]; otherwise the energy damage drains power. [[CSrvEqObj::ApplyDamageList]] applies the entries, notifies the clients and destroys an object whose hit points are gone.

:::excerpt CSrvEqObj::MunitionHit
from: Archetype::CMunitionArchetype const\* const munition = hit.Munition;
to: DamagePower\(munition->EnergyDamage, damage\);
:::
