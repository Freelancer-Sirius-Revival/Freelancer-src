// The meshes of effects: a factory that alchemy.dll asks for one mesh per mesh particle.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#pragma once

// Creates the factory and gives it to the effect runtime. Does nothing without the runtime or when
// there is a factory already.
void BindEffectMeshFactory();
void ReleaseEffectMeshFactory();
