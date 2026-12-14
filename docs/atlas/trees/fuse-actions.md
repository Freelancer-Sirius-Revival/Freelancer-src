---
title: Fuse actions
summary: CFuseAction subclasses schedule visual effects on the client and damage, destruction and cargo drops on the server.
icon: effect
root: CFuseAction
subjects: [effects-and-lights, projectiles-damage-and-shields]
---
A fuse starts a timed sequence of actions when an event occurs, such as a ship losing enough hull health or breaking apart. Common.dll defines the base classes. The client and server each read the same fuse INI files. The client plays effects on [client objects](#/tree/client-objects). The server applies damage to [server objects with equipment](#/tree/server-objects).

## Classes
- [[CFuseAction]] (effect): stores a trigger time or random time range, the load count and the parts already affected.
- [[CClientFuseAction]] (render): adds the client game object the action runs on.
- [[CClientIgniteFuseAction]] (effect): `[ignite_fuse]`: lights another fuse on the host.
- [[CClientImpulseAction]] (physics): `[impulse]`: pushes nearby debris away from a hardpoint.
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
