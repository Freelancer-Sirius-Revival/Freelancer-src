# Alchemy: effect library and `.ale` files

`alchemy.dll` loads particle effects from `.ale` files, simulates them and draws them. This page documents the two libraries of an effect file and their format. [Alchemy effects](../architecture/alchemy-effects.md) describes the node types, the evaluation of properties and how the INI files name an effect. The sources are in `src/Engine/Alchemy/`, the interfaces in `src/include/Alchemy/Alchemy.h`.

| Library | Content |
|---|---|
| Node library (`IFxNodeLibrary`) | Emitters, appearances and fields with their properties, by the CRC of the node name |
| Effect library (`IFxEffectLibrary`) | Effects: which nodes they use and how these are connected, by the CRC of the effect name |

`CreateEffect` clones the nodes of an effect, connects the parents and children, then each emitter with its appearance and each appearance with its fields. A clone shares the properties of its node. The CRC of a name depends on upper and lower case.

## File format

An `.ale` file is a [UTF archive](readfile.md#utf-archive-format) with the nodes `ALEffectLib\ALEffectLib` and `AlchemyNodeLibrary\AlchemyNodeLibrary`. Numbers are little-endian. A string is a uint16 with the number of bytes, including the terminating zero, then the bytes. An odd number is followed by one more byte.

### ALEffectLib

| Type | Field |
|---|---|
| float | Version, 1.0 or 1.1 |
| int32 | Number of effects |

Each effect:

| Type | Field |
|---|---|
| string | Name |
| 16 bytes | Only from version 1.1; not used, but kept when the file is saved |
| int32, 16 bytes each | Nodes: kind (0 is a node of the library, another value a group), CRC of the node name, ID of the parent (0x8000 for none), ID |
| int32, 8 bytes each | Connections: ID of the emitter or appearance, ID of its appearance or field |

### AlchemyNodeLibrary

The version (float) and the number of nodes (int32) are followed by the nodes. Each node starts with its class name (string), then has its properties. The class name is that of a DACOM component. The loader stops at a class that does not exist and keeps the nodes before it.

A property starts with a uint16. 0 ends the node. Otherwise the low 15 bits are the kind, and a uint32 with the CRC of the property name and the value follow.

| Kind | Value |
|---|---|
| 0x001 | Bool; the value is bit 15 of the kind, no further bytes |
| 0x002, 0x003 | int32, float |
| 0x100 | Curve: mode (byte), number of keys (byte), then time and value (floats) of each key |
| 0x101 | Colour curve: as 0x100, with three floats per value |
| 0x102 | Animated value: weight (float), loop type (uint16), number of keys (uint16), then time and three floats for each key |
| 0x103 | String |
| 0x104 | Two uint32 |
| 0x105 | Transform: three modes (one byte each) and a byte; if its bit 7 is set, nine values of kind 0x202 follow |
| 0x200, 0x201, 0x202 | Curves of kind 0x100, 0x101 or 0x102 over the parameter of the effect: mode (byte), number of curves (byte), then a parameter (float) and a curve each |

In version 1.0, the kinds 0x100 to 0x102 mean 0x200 to 0x202, and these have one curve without mode, number and parameter.

No node class has a property of the kinds 0x100 to 0x102. Version 1.1 uses them only within the kinds 0x200 to 0x202.

The loader skips a property that the node class does not have, except one of the kinds 0x100 to 0x102, 0x105 and 0x201. It does not read the value of such a property or of an unknown kind, so all data after it is read wrongly. The modes of a curve are listed in `Ramp.h`, the kinds in `NodePropertySet.h`.

## Rules for the code

- All Alchemy objects share one mesh factory, one effect library and one node library (`CFXRuntime`). The references are borrowed, so the caller must unbind them before it destroys an object.
- A callback of `EnumerateArchetypes` must not change the library.
- The name that `MakeUniqueName` returns is valid until the next call.
- Particles are stored in pools, one per kind of appearance (`AppearancePool.h`). A particle must release its objects before it returns to the pool.
- An appearance draws between `BeginDraw` and `EndDraw`. `EndDraw` restores the render states, but not the texture stage states.
- Without a mesh factory a mesh appearance creates no particles.
