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
    explicit CCliDynamicAsteroidGameobj(CliDynamicAsteroid const& owner);

    int GetType(Uint& outType) const override;

    void Create(Archetype::CRootArchetype* arch) override;
    // Always false: the rocks exist only on the client.
    bool Find(WorldObjectID const& id) override;
    // The rock explodes. A shot of the player can release loot in a lootable zone.
    void OnCollision(ClientCollisionRecord const* contact, unsigned short subObjID,
                     CClientGameobj* other, unsigned short otherSubObjID) override;
    // Without a position at the place of the rock. The process of the explosion archetype must be
    // PROCESS_NONE.
    void Explode(Vector const* pos) override;

    // Both limits are per axis.
    void Place(Vector const& pos, float maxVelocity, float maxAngularVelocity);

private:
    // The manager places, fades and draws the rocks.
    friend struct CliDynamicAsteroid;

    CliDynamicAsteroid const& m_Owner;
    bool m_Active = false;    // false after the explosion
    bool m_Placed = false;    // inside the placement sphere since it was placed
    float m_Alpha = 0.0f;
    OwnedEffectCompanion m_Companion;
};
