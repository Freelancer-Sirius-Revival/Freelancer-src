// The asteroid, motor and explosion archetypes.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Common/AsteroidArchetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    // Constants local to this file.
    namespace
    {
        // The effect or the debris comes at the end of the explosion's lifetime.
        constexpr float DELAY_AT_LIFETIME_END = -1.0f;

        // [Fixes] debris_type_weights (CO-075).
        bool s_FixDebrisTypeWeights = false;

        const DecompExtended::Key EXPLOSION_KEYS[] = {
            DecompExtended::Bool("Fixes", "debris_type_weights", &s_FixDebrisTypeWeights, false,
                                 DecompExtended::SIDE_CLIENT,
                                 "Read the weights of debris_type lines below 1, so the pieces of "
                                 "exploding ships and stations use the listed debris: they trail "
                                 "smoke, stay longer and explode. Off, as in the original, such a "
                                 "weight counts as 0 and most pieces are plain debris."),
        };

        DecompExtended::Registration s_ExplosionKeysRegistration(EXPLOSION_KEYS);
    } // namespace

    std::map<unsigned, Explosion> g_ExplosionDB;

    CAsteroidArchetype::CAsteroidArchetype(ICliObj* companion)
        : CRootArchetype(companion)
        , DetectRadius(25.0f)
        , ExplosionOffset(0.0f)
        , RechargeTime(1000.0f)
    {
        ObjectType = OBJ_ASTEROID;
    }

    bool CAsteroidArchetype::Read(INIReader& reader)
    {
        if (CRootArchetype::Read(reader))
            return true;

        if (reader.IsValue("detect_radius"))
        {
            DetectRadius = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("explosion_offset"))
        {
            ExplosionOffset = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("recharge_time"))
        {
            RechargeTime = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Retail: 0x0626fd90
    AClassType CAsteroidArchetype::GetClassType() const
    {
        return A_CLASS_ASTEROID;
    }

    CDynamicAsteroidArchetype::CDynamicAsteroidArchetype(ICliObj* companion)
        : CRootArchetype(companion)
    {
        ObjectType = OBJ_DYNAMIC_ASTEROID;
    }

    // Retail: 0x062fa0b0
    bool CDynamicAsteroidArchetype::Read(INIReader& reader)
    {
        return CRootArchetype::Read(reader);
    }

    // Retail: 0x0626fe80
    AClassType CDynamicAsteroidArchetype::GetClassType() const
    {
        return A_CLASS_DYNAMIC_ASTEROID;
    }

    MotorData::MotorData()
        : Delay(0.0f)
        , Accel(15.0f)
        , Lifetime(1.5f)
    {
        Nickname.Clear();
    }

    // Retail: 0x062f7ba0
    void MotorData::Redefine(MotorData const& other)
    {
        Accel = other.Accel;
        Lifetime = other.Lifetime;
        Delay = other.Delay;
    }

    // Retail: 0x062f7b00
    bool MotorData::Read(INIReader& reader)
    {
        if (reader.IsValue("nickname"))
        {
            Nickname.ID = CreateNicknameID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("accel"))
        {
            Accel = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("delay"))
        {
            Delay = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Retail: 0x0630b730
    Explosion::Explosion(IDString const& nickname)
        : Nickname(nickname)
    {
        Reset();
    }

    // Retail: 0x0630bb30
    void Explosion::Reset()
    {
        Radius = 0.0f;
        Impulse = 0.0f;
        HullDamage = 0.0f;
        EnergyDamage = 0.0f;
        Process = PROCESS_DISAPPEAR;
        Lifetime = 0.0f;
        LifetimeMax = 10000.0f;
        Effects.clear();
        NumChildPieces = 0;
        DebrisImpulse = 5.0f;
        InnardsDebrisStartTime = DELAY_AT_LIFETIME_END;
        InnardsDebrisNum = 0.0f;
        InnardsDebrisRadius = 0.0f;
        InnardsDebrisObjects.clear();
        DebrisTypes.clear();
    }

    // True also for an unknown key.
    // Retail: 0x0630b7c0
    bool Explosion::Read(INIReader& reader)
    {
        if (reader.IsValue("radius"))
        {
            Radius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("impulse"))
        {
            Impulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("hull_damage"))
        {
            HullDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("energy_damage"))
        {
            EnergyDamage = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                LifetimeMax = Lifetime;
            else
                LifetimeMax = reader.GetValueFloat(1);
            return true;
        }
        if (reader.IsValue("effect"))
        {
            ExplosionEffect effect;
            effect.FX.ID = CreateID(reader.GetValueString(0));
            if (reader.IsValueEmpty(1))
                effect.Strength = DELAY_AT_LIFETIME_END;
            else
                effect.Strength = reader.GetValueFloat(1);
            Effects.push_back(effect);
            return true;
        }
        if (reader.IsValue("process"))
        {
            // An unknown name leaves the value as it is.
            char const* text = reader.GetValueString();
            if (CallDacomStricmp(text, "none") == 0)
                Process = PROCESS_NONE;
            else if (CallDacomStricmp(text, "shatter") == 0)
                Process = PROCESS_SHATTER;
            else if (CallDacomStricmp(text, "disappear") == 0)
                Process = PROCESS_DISAPPEAR;
            return true;
        }
        if (reader.IsValue("debris_type"))
        {
            ExplosionDebrisType debris;
            debris.Debris.ID = CreateID(reader.GetValueString(0));
            debris.Count = 0.0f;
            // Read as an integer, a weight below 1 counts as 0 (CO-075).
            if (!reader.IsValueEmpty(1))
                debris.Count = s_FixDebrisTypeWeights ? reader.GetValueFloat(1)
                                                      : (float)reader.GetValueInt(1);
            DebrisTypes.push_back(debris);
            return true;
        }
        if (reader.IsValue("num_child_pieces"))
        {
            NumChildPieces = (int)reader.ValueNum(0);
            return true;
        }
        if (reader.IsValue("debris_impulse"))
        {
            DebrisImpulse = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_object"))
        {
            InnardsDebrisObjects.push_back(CreateID(reader.GetValueString()));
            return true;
        }
        if (reader.IsValue("innards_debris_radius"))
        {
            InnardsDebrisRadius = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_start_time"))
        {
            InnardsDebrisStartTime = reader.GetValueFloat(0);
            return true;
        }
        if (reader.IsValue("innards_debris_num"))
        {
            InnardsDebrisNum = reader.GetValueFloat(0);
            return true;
        }
        return true;
    }
}
