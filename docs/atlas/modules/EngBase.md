---
module: EngBase
subjects: [rendering]
---
EngBase contains the Engine, Hardpoint and Animation components. [[EngBase::CEngineObject]] stores the model archetypes and the instance tree with its joints and transforms. The Animation component plays animation scripts and blends their channels in a mixer.

## Entry points
- [[EngBase::CEngineObject]]: model archetypes, instances and joints.
- [[CHardpointObject]]: the hardpoints of a model.
- [[CAnimationObject]]: animation scripts and playback.
