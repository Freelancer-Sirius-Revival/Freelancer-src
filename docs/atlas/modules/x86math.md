---
module: x86math
subjects: [math]
---
x86math implements matrix, transform, quaternion and vector operations for [[CI3DMathEngine]], with a table for fast reciprocal square roots. Its headers declare the math types used throughout the game.

## Entry points
- [[CI3DMathEngine]]: the interface of the math engine.
- [[CMathEngine]]: its implementation.
- [[Vector]]: the vector type.
- [[Matrix]]: the matrix type.
