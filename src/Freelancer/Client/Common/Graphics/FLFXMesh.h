// The meshes of effects: a factory that alchemy.dll asks for one mesh per mesh particle.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#pragma once

struct IFxMeshFactory;

extern IFxMeshFactory* g_FLFXMeshFactory;

// The factory has one reference. *out is null when there is no memory; the result is always true.
bool FLFXMeshFactoryCreate(IFxMeshFactory** out);
