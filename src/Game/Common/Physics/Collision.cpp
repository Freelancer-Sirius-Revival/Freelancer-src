// The damage of collisions. Declared in Common/PhySys.h.
//
// Retail: Common.dll.

#include "PhySysInternal.h"
#include "Common/Constants.h"

// Variables local to this file.
namespace
{
    // The damage for each type.
    std::map<unsigned, float> s_CollisionDamage;
    // In m/s.
    float s_CollisionMaxImpactSpeed = 250.0f;
} // namespace

// False for another section. The first damage line of a type counts.
// Retail: 0x06302940
bool __cdecl Collision::Load(INIReader& reader)
{
    if (!reader.IsHeader("CollisionConsts"))
        return false;

    while (reader.ReadValue())
    {
        if (reader.IsValue("damage"))
        {
            unsigned typeID = DecodeType(reader.GetValueString(0));
            float amount = reader.GetValueFloat(1);
            if (typeID != 0)
            {
                s_CollisionDamage.insert(std::pair<const unsigned, float>(typeID, amount));
            }
        }
        else if (reader.IsValue("max_impact_speed"))
        {
            s_CollisionMaxImpactSpeed = reader.GetValueFloat(0);
        }
    }
    return true;
}

// max_impact_speed stays.
// Retail: 0x06302aa0
void __cdecl Collision::Free()
{
    s_CollisionDamage.clear();
}

// 0 for a type without damage.
// Retail: 0x06302b50
float __cdecl Collision::GetImpactDamageFromType(unsigned typeID)
{
    std::map<unsigned, float>::const_iterator found = s_CollisionDamage.find(typeID);
    if (found != s_CollisionDamage.end())
    {
        return found->second;
    }
    return 0.0f;
}

// The damage of the type, times the speed as a part of max_impact_speed, times the cosine between
// the speed and the normal. relVel is the velocity.
// Retail: 0x06302ba0
float __cdecl Collision::CalcCollisionDamage(unsigned typeID, Vector const& normal,
                                              Vector const& relVel)
{
    const double relVelX = (double)relVel.x;
    const double relVelY = (double)relVel.y;
    const double relVelZ = (double)relVel.z;
    const double len = sqrt((relVelX * relVelX + relVelY * relVelY) + relVelZ * relVelZ);
    if (len <= 0.0)
    {
        return 0.0f;
    }

    const double inv = 1.0 / len;
    const double dot = ((relVelZ * inv) * (double)normal.z +
                        (relVelY * inv) * (double)normal.y) +
                       (relVelX * inv) * (double)normal.x;
    const float absDot = (float)(fabs(dot));
    const float ratio = (float)(len / (double)s_CollisionMaxImpactSpeed);

    double damage = 0.0;
    std::map<unsigned, float>::const_iterator found = s_CollisionDamage.find(typeID);
    if (found != s_CollisionDamage.end())
    {
        damage = (double)found->second;
    }
    return (float)(damage * ((double)ratio * (double)absDot));
}

// If the other object is lighter, the damage is lower by the ratio of the masses.
// Retail: 0x06302cb0
float __cdecl Collision::CalcCollisionDamage(float speed, float mass, float otherMass)
{
    const double scaled = (double)g_GameConsts.CollisionDamageFactor * (double)speed;
    if (mass > otherMass)
    {
        return (float)(scaled * ((double)otherMass / (double)mass));
    }
    return (float)scaled;
}
