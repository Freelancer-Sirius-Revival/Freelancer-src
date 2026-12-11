---
title: The fuse actions
summary: CFuseAction and the timed actions of a fuse: the client's explosions, effects and impulses, and the server's damage, destruction, invincibility, tumble and cargo dump.
icon: effect
root: CFuseAction
subjects: [effects-and-lights, projectiles-damage-and-shields]
---
A fuse is a timeline of actions that runs when the fuse is lit, for example when a ship's hull falls below a threshold or it dies. Common.dll owns the base classes only: freelancer.exe and Server.dll each read the fuse ini files with their own action classes, so the client side shows the fuse and the server side decides its damage. The client's actions run on a game object of the [client object tree](#/tree/client-objects), the server's on an equipment-carrying object of the [server object tree](#/tree/server-objects).

## Classes
- [[CFuseAction]] (effect): the base: the trigger time or its random range, the load count and the sub-objects it has been triggered for.
- [[CClientFuseAction]] (render): adds the client game object the action runs on.
- [[CClientIgniteFuseAction]] (effect): `[ignite_fuse]`: lights another fuse on the host.
- [[CClientImpulseAction]] (physics): `[impulse]`: pushes the debris within a radius of a hardpoint away with a force.
- [[CStartCameraParticlesAction]] (effect): `[start_cam_particles]`: starts an effect on the camera particles at the host.
- [[CStartEffectAction]] (effect): `[start_effect]`: starts an effect at the host or one of its hardpoints, attached to it or left in the world.
- [[CStartExplosionAction]] (effect): `[start_explosion]`: starts an explosion at a hardpoint of the host.
- [[CServerFuseAction]] (server): adds the server object the action runs on.
- [[CDamageGroupAction]] (shield): `[damage_group]`: damages a named group of the owner.
- [[CDamageHardpointAttachmentAction]] (gun): `[damage_hp_attachment]`: damages the equipment on a named hardpoint of the owner.
- [[CDamageRootAction]] (shield): `[damage_root]`: damages the owner's hull.
- [[CDestroyGroupAction]] (gun): `[destroy_group]`: destroys a named or random group of the owner.
- [[CDestroyHardpointAttachmentAction]] (gun): `[destroy_hp_attachment]`: destroys the equipment on a named or random hardpoint of the owner.
- [[CDestroyRootAction]] (gun): `[destroy_root]`: destroys the owner.
- [[CDumpCargoAction]] (cargo): `[dump_cargo]`: dumps the owner's cargo from a hardpoint.
- [[CIgniteFuseAction]] (effect): `[ignite_fuse]`: lights another fuse on the owner.
- [[CImpulseAction]] (physics): `[impulse]`: an explosion at a hardpoint of the owner.
- [[CMakeInvincibleAction]] (shield): `[make_invincible]`: turns the owner's fuse invincibility on or off.
- [[CTumbleAction]] (ship): `[tumble]`: sets a non-player ship spinning with random throttles.
