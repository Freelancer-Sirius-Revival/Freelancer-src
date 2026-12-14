---
module: EngBase
subjects: [rendering]
---
EngBase manages model archetypes, instances, joints and hardpoints. [[EngBase::CEngineObject]] tracks joint hierarchies and transforms. The animation system handles scripts, channels and mixing.

## Entry points
- [[EngBase::CEngineObject]]: model archetypes, instances and joints.
- [[CHardpointObject]]: the hardpoints of a model.
- [[CAnimationObject]]: animation scripts and playback.
