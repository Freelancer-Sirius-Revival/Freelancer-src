// The appearance of a drawn compound: values for the materials of its instances, one directional
// light, the override materials and the drawing itself.
//
// Retail: flmaterials.dll, IFLAppearance.

#pragma once

#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"

struct ICamera;

// Index for GetOverrideMaterial.
enum OverrideMaterial : unsigned long
{
    OVERRIDE_COLORIZE = 0,
    OVERRIDE_WIRE = 1,
    OVERRIDE_WIRE2 = 2,
    OVERRIDE_CLOAK = 3,
    OVERRIDE_ENV_MAP = 4,
    OVERRIDE_BACKDROP = 5,
    OVERRIDE_STARSPHERE = 6,
    OVERRIDE_SHADOW = 7,
    OVERRIDE_VISIBLE_COUNTER = 8,
    OVERRIDE_MATERIAL_COUNT
};

// An instance that throws a shadow on the floor below it.
struct ShadowInstance
{
    InstanceIndex ID;
    float FloorHeight;
};

struct VisibleGeometryCounts
{
    unsigned long Submissions = 0;
    unsigned long Indices = 0;
    unsigned long Vertices = 0;
};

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
    // index: OverrideMaterial. The material belongs to the appearance.
    virtual Genresult DACOM_API GetOverrideMaterial(unsigned long index, void** out) const = 0;
    virtual Genresult DACOM_API DrawBackdrop(ICamera* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawStarsphere(ICamera* camera, InstanceIndex extra) = 0;
    virtual Genresult DACOM_API DrawFadingShadows(ICamera* camera, const ShadowInstance* instances,
                                                  int instanceCount) = 0;
    virtual Genresult DACOM_API DrawFixedShadows(ICamera* camera, const ShadowInstance* instances,
                                                 int instanceCount) = 0;
    // outCounts is unchanged when the override material is missing.
    virtual Genresult DACOM_API CountVisibleGeometry(ICamera* camera, InstanceIndex instance,
                                                     VisibleGeometryCounts* outCounts) = 0;
};
