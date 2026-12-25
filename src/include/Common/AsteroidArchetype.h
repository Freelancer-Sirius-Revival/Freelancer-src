// The asteroid archetypes: CAsteroidArchetype and CDynamicAsteroidArchetype.
//
// Retail: Common.dll, classes Archetype::Asteroid and Archetype::DynamicAsteroid.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // An asteroid or an asteroid mine.
    struct COMMON_API CAsteroidArchetype : public CRootArchetype  // retail: Asteroid
    {
    public:
        explicit CAsteroidArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type

        float GetDetectRadius() const { return DetectRadius; }  // retail: get_detect_radius
        float GetRechargeTime() const { return RechargeTime; }  // retail: get_recharge_time
        float GetOffsetDist() const { return ExplosionOffset; }  // retail: get_offset_dist

        float DetectRadius;
        float ExplosionOffset;
        float RechargeTime;
    };

    // A dynamic asteroid. HitPts is 0 by default.
    struct COMMON_API CDynamicAsteroidArchetype : public CRootArchetype  // retail: DynamicAsteroid
    {
    public:
        explicit CDynamicAsteroidArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };
}
