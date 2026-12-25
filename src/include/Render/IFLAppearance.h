// The appearance of a drawn compound: values for the materials of its instances, one directional
// light, the override materials and the drawing itself.
//
// Retail: flmaterials.dll, IFLAppearance.

#pragma once

#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"

struct ICamera;

struct IFLAppearance : IDAComponent
{
    // The override material decides what value is: EnvMap takes a texture name, which must stay
    // valid, Cloak and Nomad take the bits of a float. The id -1 is invalid.
    virtual Genresult DACOM_API SetInstanceValue(int id, void* value) = 0;
    virtual Genresult DACOM_API GetInstanceValue(int id, void** out) const = 0;
    virtual Genresult DACOM_API RemoveInstanceValue(int key) = 0;
    // Also switches the light on.
    virtual Genresult DACOM_API SetDirectionalLight(const float* direction, const float* color) = 0;
    virtual Genresult DACOM_API SetDirectionalLightEnabled(bool flag) = 0;
    // The material belongs to the appearance.
    virtual Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) const = 0;
    virtual Genresult DACOM_API DrawBackdrop(ICamera* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawStarsphere(ICamera* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawFadingShadows(ICamera* camera, void const* instances,
                                                  void const* instanceCount, void* unused) = 0;
    virtual Genresult DACOM_API DrawFixedShadows(ICamera* camera, void const* instances, void const* instanceCount,
                                                 void* unused) = 0;
    // outCount receives submissions, indices and vertices. It is unchanged when the override
    // material is missing.
    virtual Genresult DACOM_API CountVisibleGeometry(ICamera* camera, InstanceIndex instance,
                                                     void* outCount) = 0;
};
