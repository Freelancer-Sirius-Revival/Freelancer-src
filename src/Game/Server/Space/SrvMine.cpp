// CSrvMine: a mine, which can seek its target.
//
// Retail: Server.dll, class Mine.

#include "SrvGameObject.h"
#include "Common/Hierarchy.h"
#include "Server/StarSystem.h"
#include "Server/PlayerDB.h"
#include "Server/Pub.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "../../../ThirdParty/IVP/ivp_physics/ivp_core.h"
#include "IVP/ivp_real_object.h"
#include "IVP/ivp_controller.h"
#include "Common/Projectile.h"

#include <cmath>
#include <vector>

// Constants local to this file.
namespace
{
    constexpr float UNLIMITED_ACCELERATION = -1.0f;

    // Ships and solars, but no moons, planets, suns or waypoints
    const unsigned int MINE_INTRUDER_TYPES =
        OBJ_SHIP_MASK | (OBJ_SOLAR_NO_WAYPOINT_MASK & ~(OBJ_MOON | OBJ_PLANET | OBJ_SUN));

    // Adds the ships of the owner's group. An owner that is no player's current ship, such as
    // an NPC or a ship whose player has docked or died, has no group.
    void AppendGroupShips(unsigned int ownerShipID, std::vector<unsigned int>& shipIDs)
    {
        for (PlayerData* player = g_Players.TraverseActive(nullptr); player != nullptr;
             player = g_Players.TraverseActive(player))
        {
            if (player->ShipObjectID != ownerShipID)
                continue;
            if (player->Group == nullptr)
                return;

            std::vector<unsigned int> members;
            player->Group->StoreMemberList(members);
            for (const unsigned int memberID : members)
            {
                if (g_Players.IsValid(memberID) && g_Players[memberID].ShipObjectID != 0)
                    shipIDs.push_back(g_Players[memberID].ShipObjectID);
            }
            return;
        }
    }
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
    return CreateOfClass(CObject::CLASS_MINE, arch) && GetIndex() != INVALID_INSTANCE_INDEX;
}

// Retail: 0x06d02cb0
bool CSrvMine::Find(const unsigned int& id)
{
    (void)id;
    return false;
}

// A mine that does not seek also takes SeekDist as the radius: with SeekDist 0 it notices
// nothing.
// Retail: 0x06cf3560
void CSrvMine::Arm()
{
    const Archetype::CMineArchetype* const arch =
        static_cast<const Archetype::CMineArchetype*>(m_Object->GetArchetype());
    float radius;
    if (arch->SeekDist > 0.0f)
    {
        radius = arch->SeekDist;
        PhySys::CController::Register(static_cast<PhySys::CController*>(this), m_Object);
    }
    else
    {
        if (arch->DetonationDist <= 0.0f)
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
    if (cm->GetLifetime() < 0.0f)
    {
        Destroy(DESTROY_VANISH, 0);
    }
    else
    {
        if (!PhySys::GetCollisionStatePhantom(m_Phantom))
            PhySys::SetCollisionStatePhantom(m_Phantom, true);

        if (m_IntruderCount != 0)
        {
            // The owner and the ships of the group are safe for a time.
            const unsigned int safeOwnerID = cm->IsOwnerSafe() ? cm->GetOwner() : 0;
            std::vector<unsigned int> exempt(1, safeOwnerID);
            if (safeOwnerID != 0)
                AppendGroupShips(safeOwnerID, exempt);

            CSimple* closest = nullptr;
            PhySys::GetClosestPhantomIntruderPos(m_Phantom, MINE_INTRUDER_TYPES, exempt, closest,
                                                 m_Target);
            if (closest != nullptr)
            {
                const Archetype::CMineArchetype* const arch =
                    static_cast<const Archetype::CMineArchetype*>(m_Object->GetArchetype());
                const float detonationSq = (float)(
                    (double)arch->DetonationDist *
                    (double)arch->DetonationDist);

                const Vector& pos = GetPosition();
                const double dx = (double)m_Target.x - (double)pos.x;
                const double dy = (double)m_Target.y - (double)pos.y;
                const double dz = (double)m_Target.z - (double)pos.z;
                const double distSq = (dz * dz + dx * dx) + dy * dy;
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
                m_Target = {0.0f, 0.0f, 0.0f};
            }
        }
        else
        {
            m_Seeking = false;
            m_Target = {0.0f, 0.0f, 0.0f};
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
    if (kind == DESTROY_FUSE)
        SetOffArchExplosion(DamageCause::MINE, Cmine()->GetOwner());
    return true;
}

// Retail: 0x06cf3990
void CSrvMine::Added(CObject* obj)
{
    const Archetype::CMineArchetype* const arch =
        static_cast<const Archetype::CMineArchetype*>(m_Object->GetArchetype());
    if (arch->SeekDist > 0.0f)
    {
        // A seeking mine counts the objects inside.
        const CObject* const root = GetRoot(obj);
        if (root != nullptr && IsObjectClass(root, CObject::CLASS_SIMPLE))
            ++m_IntruderCount;
        return;
    }

    // Another mine explodes in the next update. The owner is safe for a time.
    CObject* const root = GetRoot(obj);
    if (root == nullptr || !IsObjectClass(root, CObject::CLASS_SIMPLE))
        return;
    const CSimple* const toucher = static_cast<CSimple*>(root);

    const CMine* const cm = Cmine();
    if (toucher->GetID() == cm->GetOwner() && cm->IsOwnerSafe())
        return;

    m_Triggered = true;
    m_TriggerObjID = toucher->GetID();
}

// Retail: 0x06cf3a50
void CSrvMine::Deleted(CObject* obj)
{
    const Archetype::CMineArchetype* const arch =
        static_cast<const Archetype::CMineArchetype*>(m_Object->GetArchetype());
    if (arch->SeekDist <= 0.0f)
        return;
    const CObject* const root = GetRoot(obj);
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

    const Vector velocity = GetVelocity();
    const Vector& pos = GetPosition();
    Vector dir;
    dir.z = (float)((double)m_Target.z - (double)pos.z);
    dir.y = (float)((double)m_Target.y - (double)pos.y);
    dir.x = (float)((double)m_Target.x - (double)pos.x);

    const double lengthSq = ((double)dir.z * (double)dir.z +
                             (double)dir.y * (double)dir.y) +
                            (double)dir.x * (double)dir.x;
    const double inverse = 1.0 / std::sqrt(lengthSq);
    dir.x = (float)((double)dir.x * inverse);
    dir.y = (float)((double)dir.y * inverse);
    dir.z = (float)((double)dir.z * inverse);

    const float speed = (float)(
        ((double)dir.z * (double)velocity.z +
         (double)velocity.y * (double)dir.y) +
        (double)velocity.x * (double)dir.x);

    const Archetype::CMineArchetype* const arch =
        static_cast<const Archetype::CMineArchetype*>(m_Object->GetArchetype());
    const double missing = (double)arch->TopSpeed - (double)speed;
    float delta = (float)missing;
    // Also true for NaN, from a mine at the position of its target.
    if (!(missing > 0.0))
        return;

    if (arch->TopSpeed <= delta)
        delta = arch->TopSpeed;

    const float dt = eventSim->delta_time;
    if (arch->Acceleration != UNLIMITED_ACCELERATION)
    {
        const double cap = (double)arch->Acceleration * (double)dt;
        if ((double)delta > cap)
            delta = (float)cap;
    }

    // makes up for the drag
    const double dragDt = ((double)arch->LinearDrag / (double)arch->Mass) *
                          (double)dt;
    const double k = ((double)delta + (double)speed) * dragDt +
                     (double)delta;

    const IVP_Real_Object* const body = static_cast<IVP_Real_Object*>(m_Object->BodyPtr);
    Vector& coreSpeed = body->core->Speed;
    coreSpeed.x = (float)((double)dir.x * k + (double)coreSpeed.x);
    coreSpeed.y = (float)((double)dir.y * k + (double)coreSpeed.y);
    coreSpeed.z = (float)((double)dir.z * k + (double)coreSpeed.z);
}

// Any hit destroys the mine.
// Retail: 0x06cf4230
void CSrvMine::DamageSubObj(const SubObjDamage& hit, DamageList& damage)
{
    (void)hit;
    damage.Destroyed = true;
}

// Munitions that seek destroy the mine at once.
// Retail: 0x06cf4240
void CSrvMine::MunitionHit(const MunitionImpact& hit, DamageList& damage)
{
    if (hit.Munition->Seeker != Archetype::CMunitionArchetype::SEEKER_NONE)
    {
        damage.Destroyed = true;
        return;
    }
    CSrvGameObject::MunitionHit(hit, damage);
}
