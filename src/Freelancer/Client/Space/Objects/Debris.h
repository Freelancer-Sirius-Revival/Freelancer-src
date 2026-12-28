// The [Debris] archetypes (debris= in [Data] of DATA\freelancer.ini) and the debris game object,
// a flying piece of a wreck that explodes or vanishes.
//
// Retail: freelancer.exe, Client\space\Debris.cpp.

#pragma once

#include "GameObj.h"
#include "Common/Archetype.h"
#include "Common/FLIDMaker.h"

class INIReader;

enum DebrisDeathMethod : int
{
    DEBRIS_EXPLODING = 0,
    DEBRIS_VANISHING = 1,
};

struct DebrisArch
{
    DebrisArch();

    float LifetimeMin;    // lifetime = min[, max] in seconds. Without a max, or with one below min, both
                          // are min.
    float LifetimeMax;
    DebrisDeathMethod DeathMethod;  // death_method = exploding | vanishing
    IDString Explosion;
    IDString Trail;
    float LinearDrag;
    Vector AngularDrag;
};

// False for a section without a nickname and for a nickname that exists already (a warning unless
// quiet).
bool ReadDebrisArch(INIReader* reader, bool quiet);
// Returns how many archetypes were added.
int LoadDebrisArchFile(char const* path, bool quiet);
void ShutdownDebrisArchDB();
// Null for an unknown nickname.
DebrisArch* FindDebrisArch(IDString const* nickname);
DebrisArch* GetDefaultDebrisArch();

class CClientDebrisGameobj : public CClientGameobj
{
public:
    CClientDebrisGameobj();
    ~CClientDebrisGameobj() override;

    int GetType(Uint& outType) const override;

    void Create(Archetype::CRootArchetype* arch) override;
    bool Find(WorldObjectID const& id) override;
    // At the end of the lifetime the debris explodes or vanishes.
    void Update(float dt) override;
    LodResult PickLOD(CSpaceCamera* camera, LodResult cached) override;
    void Explode(Vector const* pos) override;

    void Init(DebrisArch const* arch);

private:
    // m_WatchListed holds the low byte of this value for the contact lists of the HUD.
    DebrisDeathMethod m_DeathMethod = DEBRIS_EXPLODING;
    float m_LifetimeMin = 0.0f;
    float m_LifetimeMax = 0.0f;
    Archetype::Explosion* m_Explosion = nullptr;
    float m_Remaining = 0.0f;              // Seconds.
    // False once the debris was out of view or too far away.
    bool m_NeverCulled = true;
};

// For an object that exists: a part that came off or a piece of an explosion. The debris takes
// the object over.
CClientDebrisGameobj* CreateDebrisGameobjForObject(CObject* object, DebrisArch const* arch);
// Creates the object from a simple archetype, with its own physics body.
CClientDebrisGameobj* CreateDebrisGameobjFromArch(Archetype::CRootArchetype* arch,
                                                  DebrisArch const* debrisArch,
                                                  Vector const* pos);
