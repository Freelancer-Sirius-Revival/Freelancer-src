// CSrvCounterMeasure: a countermeasure that diverts missiles.
//
// Retail: Server.dll, class CounterMeasure.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Projectile.h"

#include <cstdlib>

// Variables local to this file.
namespace
{
    int const MAX_COUNTERMEASURE_HITS = 30;
    CObject* s_CounterMeasureHits[MAX_COUNTERMEASURE_HITS];
} // namespace

// Retail: 0x06ce6170
CSrvCounterMeasure::CSrvCounterMeasure()
{
}

// Retail: 0x06ce61f0
unsigned int CSrvCounterMeasure::GetTypeBits() const
{
    return OBJ_COUNTERMEASURE;
}

CCounterMeasure* CSrvCounterMeasure::Ccountermeasure() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_COUNTER_MEASURE))
        return nullptr;
    return static_cast<CCounterMeasure*>(obj);
}

// Retail: 0x06ce6200
bool CSrvCounterMeasure::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_COUNTER_MEASURE);

    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_SIMPLE))
        narrowed = nullptr;
    narrowed->Open(arch);

    return GetIndex() != INVALID_INSTANCE_INDEX;
}

// Countermeasures cannot be found by id.
// Retail: 0x06d02cb0
bool CSrvCounterMeasure::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// Retail: 0x06ce6280
bool CSrvCounterMeasure::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    CCounterMeasure* const cm = Ccountermeasure();
    cm->Update(dt, CObject::UPDATE_DEFAULT);

    // also NaN
    if (!(cm->GetLifetime() >= 0.0f))
        Destroy(DESTROY_VANISH, 0);

    return !IsDestroyed();
}

// Each missile of another owner in range is diverted with the probability DiversionPctg.
// Retail: 0x06ce6300
void CSrvCounterMeasure::DivertMissiles()
{
    Archetype::CCounterMeasureArchetype const* const arch =
        static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
    int const count = PhySys::FindSphereCollisions(GetOwnerSystem()->GetSystemInfo()->NicknameID,
                                                   GetPosition(), arch->Range,
                                                   s_CounterMeasureHits, MAX_COUNTERMEASURE_HITS);

    for (int index = 0; index < count; ++index)
    {
        CObject* const hit = s_CounterMeasureHits[index];
        if (hit == nullptr || !IsObjectClass(hit, CObject::CLASS_GUIDED))
            continue;

        CCounterMeasure* const cm = Ccountermeasure();
        if (static_cast<CProjectile*>(hit)->GetOwner() == cm->GetOwner())
            continue;

        CSrvGameObject* const missile = GetOwnerSystem()->FindObject(static_cast<CSimple*>(hit)->GetID());
        if (missile == nullptr)
            continue;

        // 0 to 99
        int const roll = (std::rand() * 100) / (RAND_MAX + 1);

        Archetype::CCounterMeasureArchetype const* const rollArch =
            static_cast<Archetype::CCounterMeasureArchetype const*>(m_Object->GetArchetype());
        if (roll > rollArch->DiversionPctg)
            continue;

        static_cast<IObjAffect*>(missile)->SetTarget(static_cast<IObjRW*>(this),
                                                      SUBOBJ_ID_NONE, 0);
    }
}

// Only DESTROY_FUSE sets off the explosion.
// Retail: 0x06ce63f0
bool CSrvCounterMeasure::Destroy(DestroyType kind, unsigned int objID)
{
    CSrvGameObject::Destroy(kind, objID);

    // An explosion needs a radius and an effect.
    if (kind != DESTROY_FUSE)
        return true;

    if (m_Object->GetArchetype()->ExplosionArch.IsEmpty())
        return true;

    Archetype::Explosion* const explosion =
        Archetype::GetExplosion(m_Object->GetArchetype()->ExplosionArch);
    if (explosion != nullptr &&
        (double)explosion->Radius > EXPLOSION_THRESHOLD &&
        ((double)explosion->Impulse > EXPLOSION_THRESHOLD ||
         (double)explosion->HullDamage > EXPLOSION_THRESHOLD ||
         (double)explosion->EnergyDamage > EXPLOSION_THRESHOLD))
    {
        ExplosionDamageEvent blast;
        blast.ExplodingObjID = GetID();
        blast.InflictorID = static_cast<CProjectile*>(m_Object)->GetOwner();
        blast.Cause = DamageCause::EXPLOSION;
        blast.Position = GetPosition();
        blast.ExplosionArch = explosion;
        blast.SkipCollisionGroup = nullptr;
        GetOwnerSystem()->Explode(blast);
    }

    return true;
}

// Any hit destroys it.
// Retail: 0x06cf4230
void CSrvCounterMeasure::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Retail: 0x06cf4230
void CSrvCounterMeasure::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}
