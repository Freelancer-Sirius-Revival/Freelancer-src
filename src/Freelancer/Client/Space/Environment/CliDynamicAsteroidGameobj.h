// A rock of a [DynamicAsteroids] section. CliDynamicAsteroid places the rocks.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Space/Effects/EffectCompanion.h"
#include "CliDynamicAsteroid.h"
#include "Space/Objects/GameObj.h"
#include "Common/FLIDMaker.h"

struct CSpaceCamera;

// A rock that flies freely near the camera. Shooting it can release loot.
class CCliDynamicAsteroidGameobj : public CClientGameobj
{
public:
    explicit CCliDynamicAsteroidGameobj(CliDynamicAsteroid* owner);

    int GetType(Uint& outType) const override;

    void Create(Archetype::CRootArchetype* arch) override;
    // Always false: the rocks exist only on the client.
    bool Find(const unsigned& id) override;
    // A projectile takes health from the rock; at 0 it explodes. A shot of the player can release
    // loot in a lootable zone.
    void OnCollision(const ClientCollisionRecord* contact, const void* subObjID,
                     CClientGameobj* other, const void* otherSubObjID) override;
    // Without a position at the place of the rock. The process of the explosion archetype must be
    // PROCESS_NONE.
    void Explode(const Vector* pos) override;

    // Both limits are per axis. The effect of the rock starts at intensity 0.
    void Place(const Vector* pos, float maxVelocity, float maxAngularVelocity);
    // Health back to the hit_pts of the archetype, each time the manager places the rock.
    void ResetHealth();

    // CClientGameobj::m_DynamicAsteroidOwner
    CliDynamicAsteroid* GetOwner() const;
    void SetOwner(CliDynamicAsteroid* owner);

private:
    // The manager places, fades and draws the rocks.
    friend struct CliDynamicAsteroid;

    bool m_Active;            // false after the explosion
    bool m_Placed;            // inside the placement sphere since it was placed
    float m_Health;           // until a projectile destroys it
    float m_Alpha;
    OwnedEffectCompanion m_Companion;
};
