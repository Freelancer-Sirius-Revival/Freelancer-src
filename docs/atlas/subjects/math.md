---
title: Math
summary: Vectors, transforms, quaternions, splines and floating-point precision.
icon: math
order: 17
---
Freelancer uses [[Vector]], [[Matrix]], [[Quaternion]] and [[Transform]] throughout the game. x86math.dll exports the matrix, transform, quaternion and vector operations, for example [[RotateVector]] and [[MultiplyTransforms]]. Common.dll adds coordinate systems ([[Csys]]) and Catmull-Rom splines for AI. Thorn has its own spline paths for cutscenes. Where precision affects physics or comparisons, [[X87Cos]] and [[MsvcrtAtof]] preserve the original floating-point results.

## Entry points
- [[Vector]]: three floating-point coordinates.
- [[Matrix]]: the 3x3 rotation matrix.
- [[Quaternion]]: rotations in packets and in the physics.
- [[Transform]]: a rotation and a position.
- [[RotateVector]]: a matrix times a vector.
- [[MultiplyTransforms]]: the product of two transforms.
- [[Csys]]: a coordinate system with conversions between frames.
- [[ICRSplineSegment]]: evaluates a Catmull-Rom segment, calculates arc length and searches for parameters.
- [[X87Cos]]: a cosine with the precision of the original's x87 code.
- [[MsvcrtAtof]]: converts decimal INI values to doubles with the original runtime's precision.

## Modules
- x86math: the 3D maths functions and the math headers in `src/include/Math`.
- Common: [[Csys]], the splines of the AI and the vector helpers.
- Thorn: spline paths and parametric curves for cutscenes.
- alchemy: the numeric kernels of the particle engine.
