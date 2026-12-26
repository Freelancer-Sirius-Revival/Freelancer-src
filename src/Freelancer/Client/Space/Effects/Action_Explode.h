// The action of an exploding game object, from [Explosion].
//
// Retail: freelancer.exe, Client\space\explosion.cpp.

#pragma once

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/ActionDB.h"
#include "Common/Csys.h"

#include <vector>

class CClientGameobj;
enum class ClientGameobjKind : int;
struct CObject;
struct DebrisArch;
namespace Archetype { struct ExplosionDebrisType; }

class CAction_Explode : public IAction
{
public:
    // Starts the explosion: pushes the objects around it, flashes the damage indicator and starts
    // the first effects.
    static CAction_Explode* Create(Archetype::Explosion* arch, CClientGameobj* gameobj,
                                  const Vector* pos);

    // False when the explosion is over.
    bool Update(float dt) override;
    ~CAction_Explode() override;

private:
    CAction_Explode(Archetype::Explosion* arch, CClientGameobj* gameobj, const Vector& pos);

    // A negative delay means the end of the lifetime.
    bool LifetimeEndedThisTick() const;
    bool DelayReachedThisTick(float delay) const;

    // Only when the centre of mass is inside the radius.
    void ApplyImpulse(CClientGameobj* target);
    // The steps of Create.
    void ApplyImpulses();
    void ApplyImpulseToKind(ClientGameobjKind kind);
    void FlashDamageIndicator() const;
    // PROCESS_SHATTER: breaks the object into debris.
    void Shatter();
    // instance and everything below it.
    void CollectChildPieces(long instance, int maxPieces, std::vector<CObject*>& pieces);
    // innards_debris_num pieces.
    void SpawnInnardsDebris();

    Archetype::Explosion* m_Arch;
    CClientGameobj* m_Gameobj;
    Vector m_Pos;
    // Seconds, a random value between the lifetimes of the archetype.
    float m_Lifetime;
    float m_Elapsed;                // seconds; EXPLODE_NOT_UPDATED before the first update
    float m_PrevElapsed;            // one update earlier
};

// By weight. An unknown name gives the default debris with a warning.
DebrisArch* PickExplosionDebrisArch(const std::vector<Archetype::ExplosionDebrisType>* types);
