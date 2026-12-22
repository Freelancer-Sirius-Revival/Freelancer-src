# x86math.dll: 3D maths

`x86math.dll` exports the functions for matrices, transforms, quaternions and vectors that the other modules use. This page documents their names, their numeric behaviour and the differences from the original component.

The functions are declared in [X86Math.h](../../src/include/X86Math/X86Math.h) and defined in `src/Engine/X86Math/X86Math.cpp`. The types are in [Math3D.h](../../src/include/Math/Math3D.h). Each module links `x86math.lib`.

## Types

- `Vector`: 12 bytes, x, y, z.
- `Matrix`: 36 bytes, 3x3, row by row. `RotateVector(m, v)` is `m * v`, so the x of the result is row 0 times `v`.
- `Transform`: 48 bytes, a `Matrix` and the translation.
- `Quaternion`: 16 bytes, w, x, y, z.

## Functions

In the original, the DLL exports nothing. It registers the DACOM component `3DMathEngine`, and each module creates the component by name and calls its interface. The decomp has functions in place of the methods:

| Function | Method in the original's vtable |
|---|---|
| `InvertMatrix` | `+0x0C` |
| `ScaleMatrix` | `+0x10` |
| `Determinant` | `+0x14` |
| `MultiplyQuaternions` | `+0x18` |
| `MultiplyTransforms` | `+0x1C` |
| `MultiplyMatrices` | `+0x20` |
| `RotateVectorByQuaternion` | `+0x24` |
| `TransformPoint` | `+0x28` |
| `RotateVector` | `+0x2C`, `+0x30` (takes a transform) |
| `InverseRotateVector` | `+0x38`, `+0x34` (takes a transform) |
| `InverseTransformPoint` | `+0x3C` |
| `TransformPoints` | `+0x40` |
| `RotateVectors` | `+0x44` |
| `InverseRotateVectors` | `+0x48` |
| `InverseTransformPoints` | `+0x4C` |
| `MatrixToQuaternion` | `+0x50` |
| `QuaternionToMatrix` | `+0x54` |
| `BlendQuaternions` | `+0x58` |
| `InvertAffineTransform` | `+0x5C` |
| `FastInverseSqrt` | `+0x60` |
| `FastSqrt` | `+0x64` |

## Numeric behaviour

- The results reach physics and packets. The order of the additions and the places where a value is rounded to `float` are part of the result. The module is compiled for the x87 unit, and the functions are not inlined into the callers. After a change, compare the results bit by bit at 24 and 53 bit precision.
- When the determinant is at most `1e-8` in magnitude, `InvertMatrix` and `InvertAffineTransform` return false and write the adjugate, not divided by the determinant.
- `FastInverseSqrt` takes its first guess from a table of 1024 bytes and does two Newton steps `(3 - y²x) * y * 0.5`. `FastSqrt` is that result times x. The table is filled when the DLL loads. The entry of mantissa 1.0 is set to `0xFF`, because the computed byte wraps to 0.
- `BlendQuaternions` is a normalized linear blend. With a negative dot product it blends towards `-b`. A zero length is not tested.
- `MatrixToQuaternion` starts with w for a positive trace and with the largest diagonal element otherwise.
- When a signalling NaN meets another NaN, the compiler's order of the operands decides which NaN comes out.

## Differences from the original

- The component `3DMathEngine` does not exist.
- The functions return a new value. In the original methods, a result that is also an input is overwritten while it is read.
- The original's list methods for matrices and transforms choose one of 27 kernels per matrix row, by which elements are 0 or 1. The decomp calls the function for one vector, and the last bit can differ.
