---
module: Deformable2
subjects: [rendering]
---
Deformable2 is the DACOM component that EngBase attaches to an engine for deformable characters. It loads skeletons, bones, mesh parts, levels of detail and the eye material, and skins and draws each character. Each character has its own animation and inverse kinematics events.

## Entry points
- [[CDeformInstance]]: one deformable character.
- [[CMeshArchetype]]: mesh data for one character part.
