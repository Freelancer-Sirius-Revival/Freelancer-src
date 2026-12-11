---
title: Math
summary: Vectors, matrices, quaternions and transforms, the 3D math engine component, coordinate systems, splines, and the float details that keep results exact.
icon: math
order: 17
---
The game's math types are [[Vector]], [[Matrix]], [[Quaternion]] and [[Transform]]. Heavy operations go through the 3D math engine component of x86math.dll ([[CI3DMathEngine]]); Common adds coordinate systems ([[Csys]]) and the Catmull-Rom splines of the AI, and Thorn its own spline paths for cut scenes. Where results feed physics or comparisons the decomp keeps the float behaviour of the original, with helpers such as [[X87Cos]] and [[MsvcrtAtof]].

## Start here
- [[Vector]]: the three-float vector of the whole game.
- [[Matrix]]: the 3x3 rotation matrix.
- [[Quaternion]]: rotations in packets and in the physics.
- [[Transform]]: a rotation and a position.
- [[CI3DMathEngine]]: the 3D math engine interface: matrix, transform, quaternion and vector operations.
- [[Csys]]: a coordinate system with conversions between frames.
- [[ICRSplineSegment]]: one Catmull-Rom segment: evaluation, arc length and parameter search.
- [[X87Cos]]: a cosine with the precision of the original's x87 code.
- [[MsvcrtAtof]]: decimal text to double exactly as the original's runtime does, for ini values.

## Where it lives
- x86math: the math engine component and the math headers in `src/include/Math`.
- Common: [[Csys]], the splines of the AI and the vector helpers.
- Thorn: the spline paths and parametric curves of cut scenes.
- alchemy: the numeric kernels of the particle engine.
