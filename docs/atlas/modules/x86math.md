---
module: x86math
subjects: [math]
---
x86math exports functions for matrices, transforms, quaternions and vectors, with a table for fast reciprocal square roots. Its headers declare the math types used throughout the game.

## Entry points
- [[RotateVector]]: a matrix times a vector.
- [[MultiplyTransforms]]: the product of two transforms.
- [[QuaternionToMatrix]]: the rotation matrix of a quaternion.
- [[Vector]]: the vector type.
- [[Matrix]]: the matrix type.
