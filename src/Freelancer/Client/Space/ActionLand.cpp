// The landing and the jump out: both move the ship from its physics controller.
//
// Retail: freelancer.exe, Client\space\ship.cpp.

#include "ActionLand.h"

#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Space/Effects/JumpEffect.h"
#include "SpaceApp.h"
#include "PlayerBehavior.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

// Helpers local to this file.
namespace
{
    constexpr float JUMP_OUT_MAX_FRACTION = 1.0f;

    // Seconds. CClientShipGameobj::RequestLand passes the same time to the docking camera.
    constexpr float LAND_SECONDS = 3.0f;
    constexpr float LAND_ACCELERATION = 50.0f;
    constexpr float LAND_MAX_SPEED = 100.0f;
} // namespace

// Until the end of the landing the ship has no collisions and no other control.
// Retail: 0x00542b70
CAction_Land::CAction_Land(CClientShipGameobj* shipGameobj, CEqObj const* dock)
{
    m_Elapsed = 0.0f;
    m_Gameobj = shipGameobj;
    if (m_Gameobj == nullptr)
        return;

    CObject* const object = m_Gameobj->GetObject();
    CShip* const ship = ObjectCast<CShip>(object, CObject::CLASS_SHIP);

    PhySys::CController::Register(this, ship);
    ship->EnableCollisionsR(false);
    ship->SetControlExclusion(CONTROL_EXCLUSION_ALL);

    // Only the orientation of launch point 0 is used.
    m_BaseID = dock->GetDockTarget();
    Vector launchPos;
    dock->LaunchPos(launchPos, m_Orient, 0);

    // Turned half way around the y axis, into the dock.
    m_Orient.e[0][0] = -m_Orient.e[0][0];
    m_Orient.e[1][0] = -m_Orient.e[1][0];
    m_Orient.e[2][0] = -m_Orient.e[2][0];
    m_Orient.e[0][2] = -m_Orient.e[0][2];
    m_Orient.e[1][2] = -m_Orient.e[1][2];
    m_Orient.e[2][2] = -m_Orient.e[2][2];

    Vector const velocity = m_Gameobj->GetVelocity();
    m_Speed = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);

    m_NoDockingCamera = !dock->Eqobjarch()->DockingCamera;

    ship->SetThrottle(0.0f);
}

// Retail: 0x00542d40
CAction_Land::~CAction_Land()
{
}

// Retail: 0x00542d10
char const* CAction_Land::GetID() const
{
    return "Land";
}

// At the end the player enters the base and any other ship is removed.
// Retail: 0x00542da0
bool CAction_Land::Update(float dt)
{
    m_Elapsed += dt;
    if (m_Gameobj == nullptr)
        return true;

    // Without a docking camera the landing ends at once.
    if (!m_NoDockingCamera && m_Elapsed < LAND_SECONDS)
        return true;

    // The action stays in the list in both cases.
    if (static_cast<IObjRW*>(m_Gameobj) == GetPlayerObjRW())
        SetPendingLandBase(&m_BaseID);
    else
        m_Gameobj->MarkForRemoval(true);
    return true;
}

// Moves the ship into the dock. It keeps its own orientation.
// Retail: 0x00542e10
void CAction_Land::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>*)
{
    if (m_Gameobj == nullptr)
        return;

    CObject* const object = const_cast<CObject*>(m_Gameobj->Cobject());

    // Only a landing with a docking camera moves the ship.
    if (m_NoDockingCamera)
        return;
    if (m_Elapsed >= LAND_SECONDS)
        return;

    float runSpeed = m_Elapsed * LAND_ACCELERATION + m_Speed;
    if (runSpeed > LAND_MAX_SPEED)
        runSpeed = LAND_MAX_SPEED;

    float const dt = eventSim->delta_time;
    float const stepX = (-m_Orient.e[0][2] * runSpeed) * dt;
    float const stepY = (-m_Orient.e[1][2] * runSpeed) * dt;
    float const stepZ = (runSpeed * -m_Orient.e[2][2]) * dt;

    Vector const& position = m_Gameobj->GetPosition();
    Vector newPosition;
    newPosition.z = stepZ + position.z;
    newPosition.y = stepY + position.y;
    newPosition.x = stepX + position.x;
    object->BeamObject(newPosition, object->GetOrientation(), false);
}

// Retail: 0x00542f10
CAction_JumpOut::CAction_JumpOut(CClientShipGameobj* ship, float duration, unsigned gateType)
{
    m_Ship = ship;
    m_Done = false;
    m_Elapsed = 0.0f;
    m_Duration = duration;
    m_GateType = gateType;

    if (m_Ship == nullptr)
        return;
    CObject* const object = m_Ship->GetObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return;

    object->EnableCollisionsR(false);
    static_cast<IObjAffect*>(m_Ship)->SetThrottle(1.0f);
    Vector zeroAxis = {0.0f, 0.0f, 0.0f};
    static_cast<IObjAffect*>(m_Ship)->SetAxisThrottle(zeroAxis);

    // The end is the gate hardpoint of the jump effect. Without an effect the ship stays where it
    // is.
    Transform startXform;
    Transform endXform;
    Transform const& shipXform = m_Ship->GetTransform();
    startXform = shipXform;
    endXform = shipXform;
    JumpShipEffect const* const effect = m_Ship->GetJumpEffect();
    if (effect != nullptr)
        endXform = effect->GateHardpointFrame;

    m_StartRotation = MatrixToQuaternion(startXform.rotation);
    m_EndRotation = MatrixToQuaternion(endXform.rotation);

    m_StartPosition = startXform.translation;
    m_EndPosition = endXform.translation;

    PhySys::CController::Register(this, object);
}

// Retail: 0x00543130
CAction_JumpOut::~CAction_JumpOut()
{
}

// Retail: 0x00543100
char const* CAction_JumpOut::GetID() const
{
    return "JumpOut";
}

// Keeps the controller awake until the time of the jump is over.
// Retail: 0x00543190
bool CAction_JumpOut::Update(float)
{
    if (!m_Done)
        PhySys::CController::Wakeup();
    return !m_Done;
}

// Moves the ship to the gate hardpoint.
// Retail: 0x005431c0
void CAction_JumpOut::do_simulation_controller(IVP_Event_Sim* eventSim,
                                              IVP_U_Vector<IVP_Core>*)
{
    double const clock = (double)eventSim->delta_time + m_Elapsed;
    m_Elapsed = (float)clock;
    if (clock > m_Duration)
    {
        m_Done = true;
        return;
    }

    // Starts slowly.
    double const fraction = clock / m_Duration;
    float eased = (float)(fraction * fraction);
    if (eased > JUMP_OUT_MAX_FRACTION)
        eased = JUMP_OUT_MAX_FRACTION;

    // In a jump hole the ship keeps its orientation.
    Quaternion rotation;
    if ((m_GateType & OBJ_JUMP_HOLE) != 0)
    {
        rotation = m_StartRotation;
    }
    else
    {
        rotation = BlendQuaternions(m_StartRotation, m_EndRotation, eased);
    }

    Vector position;
    position.x = (m_EndPosition.x - m_StartPosition.x) * eased + m_StartPosition.x;
    position.y = (m_EndPosition.y - m_StartPosition.y) * eased + m_StartPosition.y;
    position.z = (m_EndPosition.z - m_StartPosition.z) * eased + m_StartPosition.z;

    if (m_Ship == nullptr)
        return;
    CObject* const object = m_Ship->GetObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        return;
    Matrix const orientation = QuaternionToMatrix(rotation);
    object->BeamObject(position, orientation, false);
}
