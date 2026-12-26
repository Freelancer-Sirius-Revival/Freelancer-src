// Draws the meshes of the interface and tests whether a ray hits a box.
//
// Retail: freelancer.exe, Win3D engine submit helpers.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/ColorRGBA8.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Cameras/SpaceCamera.h"

extern CSpaceCamera g_Win3DSceneCamera;

// Draws in one colour. materialSelector is an index for GetOverrideMaterial. With depthTested the
// mesh is tested against the depth buffer and does not write to it. Draws nothing when the option
// SHIP_WIRES is off.
void SubmitWin3DTintedEngineInstance(ICamera* camera, InstanceIndex engineInstance,
                                     unsigned char materialSelector, unsigned long flags,
                                     const ColorRGBA8& colour, bool depthTested,
                                     float scale);

// The same with the wire material.
void SubmitWin3DTintedEngineInstanceWrapped(ICamera* camera, InstanceIndex engineInstance,
                                            bool drawChildren,
                                            const ColorRGBA8& colour,
                                            bool depthTested, float scale,
                                            unsigned long flags);

// Draws tinted with colour. useColorizeTexture replaces the texture of the mesh. Returns the result
// of RenderInstance, or 1 for an invalid instance.
int SubmitWin3DMaterialEngineInstance(ICamera* camera, InstanceIndex engineInstance, bool drawChildren,
                                      const ColorRGBA8& colour,
                                      bool depthTested, float scale,
                                      bool useColorizeTexture, unsigned long flags);

// Draws the mesh black and the wires in front of it in colour.
void SubmitWin3DOutlinedEngineInstance(ICamera* camera, InstanceIndex engineInstance,
                                       bool drawChildren, const ColorRGBA8& colour,
                                       float scale, unsigned long flags);

// rayDir starts at the origin. The edges of the box do not count.
bool Win3DRayHitsAABBHalfExtents(const Vector* halfExtents, const Transform* xform,
                                 const Vector* rayDir);

