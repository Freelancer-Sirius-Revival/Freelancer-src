// CSrvMine: a mine, which can seek its target.
//
// Retail: Server.dll, class Mine.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "../../../ThirdParty/IVP/ivp_physics/ivp_core.h"
#include "IVP/ivp_real_object.h"
#include "IVP/ivp_controller.h"
#include "Common/Projectile.h"

#include <cmath>

// Constants local to this file.
namespace
{
    constexpr float UNLIMITED_ACCELERATION = -1.0f;

    // Ships and solars, but no moons, planets, suns or waypoints
    const unsigned int MINE_INTRUDER_TYPES =
        OBJ_SHIP_MASK | (OBJ_SOLAR_NO_WAYPOINT_MASK & ~(OBJ_MOON | OBJ_PLANET | OBJ_SUN));
} // namespace

// Retail: 0x06cf3330
CSrvMine::CSrvMine()
    : m_Phantom(nullptr)
    , m_IntruderCount(0)
    , m_Seeking(false)
    , m_Triggered(false)
    , m_TriggerObjID(0)
{
    m_Target = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06cf3440
CSrvMine::~CSrvMine()
{
    PhySys::DestroyPhantom(m_Phantom);
}

// Retail: 0x06cf3400
unsigned int CSrvMine::GetTypeBits() const
{
    return OBJ_MINE;
}

CMine* CSrvMine::Cmine() const
{
    CObject* const obj = m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_MINE))
        return nullptr;
    return static_cast<CMine*>(obj);
}

// Retail: 0x06cf34e0
bool CSrvMine::Create(Archetype::CRootArchetype* arch)
{
    m_Object = CObject::Alloc(CObject::CLASS_MINE);

    // Open needs the engine instance.
    arch->CreateInstance(static_cast<IEngineInstance*>(m_Object));

    DALib::g_Engine->UpdateInstance(m_Object->GetIndex(), 0, 0.0f);

    CObject* narrowed = m_Object;
    if (narrowed == nullptr || !IsObjectClass(narrowed, CObject::CLASS_SIMPLE))
        narrowed = nullptr;
    narrowed->Open(arch);

    return GetIndex() != INVALID_INSTANCE_INDEX;
}

// Retail: 0x06d02cb0
bool CSrvMine::Find(unsigned int const& id)
{
    (void)id;
    return false;
}

// A mine that does not seek also takes SeekDist as the radius: with SeekDist 0 it notices
// nothing.
// Retail: 0x06cf3560
void CSrvMine::Arm()
{
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    float radius;
    if (arch->SeekDist > 0.0f)
    {
        radius = arch->SeekDist;
        PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);
    }
    else
    {
        if (!(arch->DetonationDist > 0.0f))
            return;
        radius = arch->SeekDist;
    }

    if (radius == 0.0f)
        return;

    PhySys::PhantomParms parms;
    parms.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    parms.PhysicalUnmoveable = 0;
    parms.ResolveCompoundMindists = 1;
    parms.Name[0] = '\0';
    parms.Position = GetPosition();
    MatrixSetIdentity(parms.Orientation);
    parms.Listener = static_cast<PhySys::CObjectCB*>(this);

    PhySys::CreatePhantom(parms, radius, m_Phantom);
    PhySys::AttachPhantom(m_Object, m_Phantom);
}

// Retail: 0x06cf36a0
bool CSrvMine::Update(float dt)
{
    if (!CSrvGameObject::Update(dt))
        return false;

    CMine* const cm = Cmine();
    cm->Update(dt, CObject::UPDATE_DEFAULT);

    // the lifetime is over
    if (!(cm->GetLifetime() >= 0.0f))
    {
        Destroy(DESTROY_VANISH, 0);
    }
    else
    {
        if (!PhySys::GetCollisionStatePhantom(m_Phantom))
            PhySys::SetCollisionStatePhantom(m_Phantom, true);

        if (m_IntruderCount != 0)
        {
            // the owner is safe for a time
            unsigned int exempt = 0;
            if (cm->IsOwnerSafe())
                exempt = cm->GetOwner();

            CSimple* closest = nullptr;
            PhySys::GetClosestPhantomIntruderPos(m_Phantom, MINE_INTRUDER_TYPES, exempt, closest,
                                                 m_Target);
            if (closest != nullptr)
            {
                Archetype::CMineArchetype const* const arch =
                    static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
                float const detonationSq = (float)(
                    (double)arch->DetonationDist *
                    (double)arch->DetonationDist);

                Vector const& pos = GetPosition();
                double const dx = (double)m_Target.x - (double)pos.x;
                double const dy = (double)m_Target.y - (double)pos.y;
                double const dz = (double)m_Target.z - (double)pos.z;
                double const distSq = (dz * dz + dx * dx) + dy * dy;
                if (distSq < (double)detonationSq)
                {
                    Destroy(DESTROY_FUSE, closest->GetID());
                }
                else
                {
                    Wakeup();
                    m_Seeking = true;
                }
            }
            else
            {
                m_Seeking = false;
                m_Target.z = 0.0f;
                m_Target.y = 0.0f;
                m_Target.x = 0.0f;
            }
        }
        else
        {
            m_Seeking = false;
            m_Target.z = 0.0f;
            m_Target.y = 0.0f;
            m_Target.x = 0.0f;
            if (m_Triggered)
                Destroy(DESTROY_FUSE, m_TriggerObjID);
        }
    }

    return !IsDestroyed();
}

// Only DESTROY_FUSE sets off the explosion. The damage counts for the owner of the mine.
// Retail: 0x06cf3870
bool CSrvMine::Destroy(DestroyType kind, unsigned int objID)
{
    CSrvGameObject::Destroy(kind, objID);

    // An explosion needs a radius and an effect.
    if (kind != DESTROY_FUSE)
        return true;

    Archetype::CRootArchetype* const arch = m_Object->GetArchetype();
    if (arch->ExplosionArch.IsEmpty())
        return true;

    Archetype::Explosion* const explosion = Archetype::GetExplosion(arch->ExplosionArch);
    if (explosion != nullptr &&
        (double)explosion->Radius > EXPLOSION_THRESHOLD &&
        ((double)explosion->Impulse > EXPLOSION_THRESHOLD ||
         (double)explosion->HullDamage > EXPLOSION_THRESHOLD ||
         (double)explosion->EnergyDamage > EXPLOSION_THRESHOLD))
    {
        ExplosionDamageEvent blast;
        blast.ExplodingObjID = GetID();
        blast.InflictorID = Cmine()->GetOwner();
        blast.Cause = DamageCause::MINE;
        blast.Position = GetPosition();
        blast.ExplosionArch = explosion;
        blast.SkipCollisionGroup = nullptr;
        GetOwnerSystem()->Explode(blast);
    }

    return true;
}

// Retail: 0x06cf3990
void CSrvMine::Added(CObject* obj)
{
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    if (arch->SeekDist > 0.0f)
    {
        // A seeking mine counts the objects inside.
        CObject* const root = GetRoot(obj);
        if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
            ++m_IntruderCount;
        return;
    }

    // Another mine explodes in the next update. The owner is safe for a time.
    CObject* const root = GetRoot(obj);
    if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
        return;
    CSimple* const toucher = static_cast<CSimple*>(root);

    CMine* const cm = Cmine();
    if (toucher->GetID() == cm->GetOwner() && cm->IsOwnerSafe())
        return;

    m_Triggered = true;
    m_TriggerObjID = toucher->GetID();
}

// Retail: 0x06cf3a50
void CSrvMine::Deleted(CObject* obj)
{
    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    if (!(arch->SeekDist > 0.0f))
        return;
    CObject* const root = GetRoot(obj);
    if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
        --m_IntruderCount;
}

// Physics step: accelerates toward the target up to TopSpeed.
// Retail: 0x06cf3aa0
void CSrvMine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    if (!m_Seeking)
        return;

    Vector const velocity = GetVelocity();
    Vector const& pos = GetPosition();
    Vector dir;
    dir.z = (float)((double)m_Target.z - (double)pos.z);
    dir.y = (float)((double)m_Target.y - (double)pos.y);
    dir.x = (float)((double)m_Target.x - (double)pos.x);

    double const lengthSq = ((double)dir.z * (double)dir.z +
                             (double)dir.y * (double)dir.y) +
                            (double)dir.x * (double)dir.x;
    double const inverse = 1.0 / std::sqrt(lengthSq);
    dir.x = (float)((double)dir.x * inverse);
    dir.y = (float)((double)dir.y * inverse);
    dir.z = (float)((double)dir.z * inverse);

    float const speed = (float)(
        ((double)dir.z * (double)velocity.z +
         (double)velocity.y * (double)dir.y) +
        (double)velocity.x * (double)dir.x);

    Archetype::CMineArchetype const* const arch =
        static_cast<Archetype::CMineArchetype const*>(m_Object->GetArchetype());
    double const missing = (double)arch->TopSpeed - (double)speed;
    float delta = (float)missing;
    if (!(missing > 0.0))
        return;

    if (!(arch->TopSpeed > delta))
        delta = arch->TopSpeed;

    float const dt = eventSim->delta_time;
    if (!(arch->Acceleration == UNLIMITED_ACCELERATION))
    {
        double const cap = (double)arch->Acceleration * (double)dt;
        if ((double)delta > cap)
            delta = (float)cap;
    }

    // makes up for the drag
    double const dragDt = ((double)arch->LinearDrag / (double)arch->Mass) *
                          (double)dt;
    double const k = ((double)delta + (double)speed) * dragDt +
                     (double)delta;

    IVP_Real_Object* const body = static_cast<IVP_Real_Object*>(m_Object->BodyPtr);
    Vector& coreSpeed = body->core->Speed;
    coreSpeed.x = (float)((double)dir.x * k + (double)coreSpeed.x);
    coreSpeed.y = (float)((double)dir.y * k + (double)coreSpeed.y);
    coreSpeed.z = (float)((double)dir.z * k + (double)coreSpeed.z);
}

// Any hit destroys the mine.
// Retail: 0x06cf4230
void CSrvMine::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Munitions that seek destroy the mine at once.
// Retail: 0x06cf4240
void CSrvMine::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (hit.Munition->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        damage.Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}
