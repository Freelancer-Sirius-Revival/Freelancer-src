// The [Motor] and [Explosion] sections.
//
// Retail: Common.dll, classes Archetype::MotorData and Archetype::Explosion.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

namespace Archetype
{
    // A [Motor] section.
    struct MotorData
    {
    public:
        MotorData();
        bool Read(INIReader& reader);
        void Redefine(MotorData const& other);

        IDString Nickname;
        float Delay;              // seconds
        float Accel;
        float Lifetime;           // seconds
    };

    // An "effect" line.
    struct ExplosionEffect
    {
        IDString FX;
        float Delay; // seconds; -1 for the end of the explosion
    };

    // A "debris_type" line.
    struct ExplosionDebrisType
    {
        IDString Debris;
        float Weight; // of the random choice
    };

    // An [Explosion] section.
    struct COMMON_API Explosion
    {
    public:
        explicit Explosion(IDString const& nickname);
        void Reset();  // retail: reset

        // The values of the "process" key.
        enum : unsigned
        {
            PROCESS_SHATTER = 0,
            PROCESS_DISAPPEAR = 1,
            PROCESS_NONE = 2,
        };
        bool Read(INIReader& reader);  // retail: read

        IDString Nickname;
        float Radius;
        float Impulse;
        float HullDamage;
        float EnergyDamage;
        unsigned Process;
        float Lifetime;
        float LifetimeMax;
        std::vector<ExplosionEffect> Effects;
        int NumChildPieces;
        float DebrisImpulse;
        float InnardsDebrisStartTime;
        float InnardsDebrisNum;
        float InnardsDebrisRadius;
        std::vector<GameArchetypeID> InnardsDebrisObjects; // ids of simple archetypes
        std::vector<ExplosionDebrisType> DebrisTypes;
    };
}
