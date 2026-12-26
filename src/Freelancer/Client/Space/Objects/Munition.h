// The game objects of shots, mines, countermeasures, missiles and loot.
//
// Retail: freelancer.exe, Client\Space\Munition.cpp and Loot.cpp.

#pragma once

#include "Space/Effects/EffectCompanion.h"
#include "GameObj.h"
#include "Space/Effects/EffectBase.h"

// Shows the const_effect of its archetype.
class CClientProjectileGameobj : public CClientSimpleGameobj
{
public:
    explicit CClientProjectileGameobj(ClientGameobjKind kind);

    void Create(Archetype::CRootArchetype* arch) override = 0;
    // Starts the const_effect, or its delay.
    void PostCreateInit() override;
    // Starts the const_effect at the end of its delay.
    void Update(float dt) override;
    void OnSurfaceCollisionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                               const CClientGameobj* other, unsigned short otherSubObjID) override;
    void Explode(const Vector* pos) override;
    // Where the const_effect is attached, in the space of the object.
    virtual void GetConstEffectTransform(Transform* out);

protected:
    // Looks the nebula up once.
    void ProjectileLazyNebula();

public:
    const EffectCompanion& GetOneShotCompanion() const { return m_OneShotCompanion; }

private:
    // An empty id starts nothing.
    void StartConstEffect(const IDString* effect, long engineIndex, const Transform& xform);

    float m_ConstEffectDelay;     // Seconds. Below 0 no effect is waiting.
    OwnedEffectCompanion m_OneShotCompanion;  // The const_effect.
};

class CClientMunitionGameobj : public CClientProjectileGameobj
{
public:
    explicit CClientMunitionGameobj(ClientGameobjKind kind);
    ~CClientMunitionGameobj() override;

    void OnCollision(const ClientCollisionRecord* contact, unsigned short subObjID,
                     CClientGameobj* other, unsigned short otherSubObjID) override;
};

struct CBeamEffect;

class CClientBeamGameobj : public CClientMunitionGameobj
{
public:
    CClientBeamGameobj();
    ~CClientBeamGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    // The beam is removed at the end of its lifetime.
    void Update(float dt) override;
    // Stops the beam and explodes at the contact point.
    void OnCollision(const ClientCollisionRecord* contact, unsigned short subObjID,
                     CClientGameobj* other, unsigned short otherSubObjID) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    // In multiplayer only for the player's own shots.
    void ReportCollisionToServer(const ClientCollisionRecord* contact, unsigned short subObjID,
                                 const CClientGameobj* other, unsigned short otherSubObjID) override;
    unsigned GetTypeBits() const override;

private:
    OwnedEffectCompanion m_Companion;
    CBeamEffect* m_BeamAlloc;   // Holds a reference. Null when the munition has no beam effect.

public:
    // lookDir is the direction of the beam in world space, used only with useLookDir.
    void ActivateEffects(const Vector* lookDir, bool useLookDir);
};

class CClientMineGameobj : public CClientProjectileGameobj
{
public:
    CClientMineGameobj();
    ~CClientMineGameobj() override;

    // A mine that explodes stands still.
    Vector GetVelocity() const override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    // The mines of this client get the full update. In multiplayer the others follow the server.
    void Update(float dt) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    void UpdateNebula(float dt) override;
};

class CClientCounterMeasureGameobj : public CClientProjectileGameobj
{
public:
    CClientCounterMeasureGameobj();
    ~CClientCounterMeasureGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    void Update(float dt) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    void UpdateNebula(float dt) override;
};

class CClientGuidedGameobj : public CClientMunitionGameobj
{
public:
    CClientGuidedGameobj();
    ~CClientGuidedGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    void Update(float dt) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    // In multiplayer only for objects of this client.
    void ReportCollisionToServer(const ClientCollisionRecord* contact, unsigned short subObjID,
                                 const CClientGameobj* other, unsigned short otherSubObjID) override;
    // The trail stays in space.
    void Explode(const Vector* pos) override;
    void UpdateNebula(float dt) override;
    unsigned GetTypeBits() const override;
    // The hardpoint HP_trail_parent, or the end of the mesh.
    void GetConstEffectTransform(Transform* out) override;

    // Not supported without a seeker. Only a change by this client goes to the server.
    int SetTarget(IObjRW* target, unsigned short subTarget, GameClientID sourceClient) override;
};

class CClientLootGameobj : public CClientSimpleGameobj
{
public:
    CClientLootGameobj();
    ~CClientLootGameobj() override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(const WorldObjectID& id) override;
    void PostCreateInit() override;
    void Update(float dt) override;
    // Only in multiplayer. The root entry damages the crate, the others its contents.
    void ApplyDamageList(const DamageList& damage) override;
    // DESTROY_TRACTORED plays the tractored_explosion.
    void Destroy(DestroyType destroyType) override;

private:
    Archetype::Explosion* m_TractoredExplosionArch;
};
