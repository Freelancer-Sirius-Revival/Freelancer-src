// IFLAppearance: the appearance interface of the render components: instance values, directional
// lighting, override materials and appearance drawing.
//
// The override materials are indexed (GetOverrideMaterial); the backdrop and the starsphere use
// them. Implemented in src/Engine/FLMaterials/FLAppearance.cpp.
//
// Retail: flmaterials.dll, IFLAppearance.

#pragma once

#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"

// Instance values, lighting, override materials and appearance drawing.
struct IFLAppearance : IDAComponent
{
    // The override material determines how to read the root instance's value. EnvMap borrows
    // a texture name, while Cloak and Nomad read the bits as a float. ID -1 is invalid.
    virtual Genresult DACOM_API SetInstanceValue(int id, void* value) = 0;
    virtual Genresult DACOM_API GetInstanceValue(int id, void** out) = 0;
    virtual Genresult DACOM_API RemoveInstanceValue(int key) = 0;
    // Enable the light and copy three floats from each vector.
    virtual Genresult DACOM_API SetDirectionalLight(const float* direction, const float* color) = 0;
    virtual Genresult DACOM_API SetDirectionalLightEnabled(unsigned char flag) = 0;
    // Borrow the material until the overrides are released.
    virtual Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) = 0;
    // Pass the camera and engine instance to g_Renderer2 with the backdrop / starsphere
    // override material.
    virtual Genresult DACOM_API DrawBackdrop(void* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawStarsphere(void* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawFadingShadows(void* camera, void* instances,
                                                  void* instanceCount, void* param4) = 0;
    virtual Genresult DACOM_API DrawFixedShadows(void* camera, void* instances, void* instanceCount,
                                                 void* param4) = 0;
    // Count submissions, indices and vertices in that order. A missing override leaves outCount untouched.
    virtual Genresult DACOM_API CountVisibleGeometry(void* camera, InstanceIndex instance,
                                                     void* outCount) = 0;
};
