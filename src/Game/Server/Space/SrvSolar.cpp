// CSrvSolar: solars on the server.
//
// Retail: Server.dll, Server\Space\Solar.cpp, class Solar.

#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Server/Controller.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include <cmath>
#include <windows.h>
#include "RPC/IClient.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "../ServerInternal.h"
#include "Common/Solar.h"
#include "Common/DecompExtended.h"

namespace
{
    constexpr float FALLBACK_ARRIVAL_COORDINATE = 35000.0f;

    // [JumpGate] arrival_distance_behind
    float s_ArrivalDistanceBehind = 350.0f;
    // [JumpGate] arrival_ring_radius
    double s_ArrivalRingRadius = 500.0;

    const DecompExtended::Key SOLAR_KEYS[] = {
        DecompExtended::Float("JumpGate", "arrival_distance_behind", &s_ArrivalDistanceBehind,
                            350.0f, DecompExtended::SIDE_SERVER, "m",
                            "Distance behind a jump gate or jump hole at which a ship arriving "
                            "through it appears. Too small a value places ships inside the "
                            "gate's hull.")
            .AtLeast(0.0),
        DecompExtended::Double("JumpGate", "arrival_ring_radius", &s_ArrivalRingRadius, 500.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "Radius of the ring round a jump gate's or jump hole's axis on "
                             "which an arriving ship appears at a random point. 0 puts every "
                             "arrival on the same point.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_SolarKeysRegistration(SOLAR_KEYS);
} // namespace

CSrvSolar::~CSrvSolar()
{
    DestroyNotify();
}

// Retail: 0x06d02c20
bool CSrvSolar::AttachExisting(CObject* obj)
{
    m_Object = obj;
    obj->AddRef();
    return m_Object != nullptr;
}

CSrvSolar::CSrvSolar()
{
}

// Retail: 0x06d02c50
bool CSrvSolar::Create(Archetype::CRootArchetype* arch)
{
    return CreateOfClass(CObject::CLASS_SOLAR, arch);
}

// Retail: 0x06d02cb0
bool CSrvSolar::Find(unsigned int const& id)
{
    // Solars cannot be found by id.
    (void)id;
    return false;
}

// Retail: 0x06d02cc0
bool CSrvSolar::Update(float dt)
{
    if (!CSrvEqObj::Update(dt))
        return false;
    Csolar()->Update(dt, CObject::UPDATE_DEFAULT);
    return true;
}

// Retail: 0x06d02d10
bool CSrvSolar::Destroy(DestroyType kind, unsigned int objID)
{
    if (!CSrvEqObj::Destroy(kind, objID))
        return false;
    GetOwnerSystem()->RemoveSolar(this);
    return true;
}

// The root of an indestructible solar takes no damage.
// Retail: 0x06d02d40
void CSrvSolar::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    if (!Csolar()->IsDestructible() && hit.SubObjID == SUBOBJ_ID_ROOT)
        return;
    CSrvEqObj::DamageSubObj(hit, damage);
}

// Tells the controllers and the behavior about a hit without damage.
void CSrvSolar::ReportHitWithoutDamage(DamageList const& damage)
{
    ObjectDamagedMessage event = {};
    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    event.InflictorID = damage.InflictorID;
    event.ObjID = GetID();
    event.Cause = damage.Cause;
    event.RelativeHealth = 1.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &event);

    IBehaviorManager* const behavior = Csolar()->GetBehaviorInterface();
    if (behavior == nullptr)
        return;

    BehaviorDamageEvent payload;
    payload.SystemID = event.SystemID;
    payload.InflictorID = event.InflictorID;
    payload.ObjID = event.ObjID;
    payload.Cause = (int)event.Cause;
    payload.Damage = event.Damage;
    payload.RelativeDamage = event.RelativeDamage;
    payload.RelativeHealth = event.RelativeHealth;
    payload.DamagedEquipType = EQUIP_TYPE_NONE;
    payload.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    BehaviorManagerEvent damageEvent;
    damageEvent.EventType = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
    damageEvent.Data = &payload;
    behavior->OnEvent(&damageEvent);
}

// A hit on the root of an indestructible solar only drains power.
// Retail: 0x06d02d90
void CSrvSolar::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    if (Csolar()->IsDestructible() || hit.SubObjID != SUBOBJ_ID_ROOT)
    {
        CSrvEqObj::MunitionHit(hit, damage);
        return;
    }

    ReportHitWithoutDamage(damage);
    DamagePower(hit.Munition->EnergyDamage, damage);
}

// Retail: 0x06d02f20
void CSrvSolar::ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out)
{
    if (Csolar()->IsDestructible())
    {
        CSrvEqObj::ExplosionHitHull(blast, out);
        return;
    }

    ReportHitWithoutDamage(out);
}

// At a jump gate or jump hole a random place on a ring behind it. At an airlock gate its own
// place, turned by 180 degrees.
// Retail: 0x06d03070
void CSrvSolar::ChooseSystemArrivalLocation(CSrvGameObject* arriving, Vector& outPos, Matrix& outOrient)
{
    (void)arriving;
    unsigned int const typeBits = GetTypeBits();

    if ((typeBits & OBJ_JUMP_GATE) != 0 || (typeBits & OBJ_JUMP_HOLE) != 0)
    {
        Transform const xform = GetTransform();
        int const random = rand();
        double const angle = (double)((float)random * RAND_SCALE_FLOAT)
                           * (double)TWO_PI_FLOAT;
        Vector local = {(float)(cos(angle) * s_ArrivalRingRadius),
                        (float)(sin(angle) * s_ArrivalRingRadius), -s_ArrivalDistanceBehind};
        outPos = TransformPoint(xform, local);
        outOrient = xform.rotation;
        return;
    }

    if ((typeBits & OBJ_AIRLOCK_GATE) != 0)
    {
        outPos = GetPosition();
        outOrient = GetTransform().rotation;
        double const pi = PI_FLOAT;
        double const c = cos(pi);
        double const s = sin(pi);
        for (int column = 0; column < 3; ++column)
        {
            double const row0 = outOrient.e[0][column];
            double const row2 = outOrient.e[2][column];
            outOrient.e[0][column] = (float)(row0 * c + s * row2);
            outOrient.e[2][column] = (float)(c * row2 - row0 * s);
        }
        return;
    }

    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
          __FILE__, __LINE__,
          "Invalid type in ChooseSystemArrivalLocation()");
    outPos = {FALLBACK_ARRIVAL_COORDINATE, 0.0f, FALLBACK_ARRIVAL_COORDINATE};
    MatrixSetIdentity(outOrient);
}

CSolar* CSrvSolar::Csolar() const
{
    CObject* obj = Cobj();
    if (obj == nullptr)
        return nullptr;
    if (!IsObjectClass(obj, CObject::CLASS_SOLAR))
        return nullptr;
    return static_cast<CSolar*>(obj);
}
