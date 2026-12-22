// CLaunchAction and CJumpInAction: a ship leaves a dock or arrives at a jump point.
//
// Retail: Common.dll, classes CLaunchAction and CJumpInAction.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "Math/X87Trig.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Equipment/EquipInternal.h"
#include "LaunchAction.h"

using namespace CmnCequip;

namespace LaunchActionVars
{
    COMMON_API float const LAUNCH_COAST_TIME = 0.5f;
    COMMON_API float const LAUNCH_DECEL_TIME = 2.5f;
}

namespace
{
    constexpr float LAUNCH_SPEED = 80.0f;
    constexpr float RING_EXIT_DISTANCE = 150.0f;  // metres ahead of the launch point

    // At most 22.5 degrees to each side.
    double RandomLaunchAngle()
    {
        float const fraction = (float)rand() / (RAND_MAX + 1.0f);
        return (double)fraction * (PI_FLOAT / 4.0f) - PI_FLOAT / 8.0f;
    }

    float s_RingExitThrottle = 1.0f;
    float s_ArrivalGlidePerSecond = 2000.0f;
    bool s_ManualLaunch = false;

    const DecompExtended::Key LAUNCH_KEYS[] = {
        DecompExtended::Bool("Launch", "manual_launch", &s_ManualLaunch, false,
                           DecompExtended::SIDE_BOTH,
                           "A ship launching from a station or capital ship is controlled by "
                           "its pilot at once, inside the bay, instead of being flown out by "
                           "the launch autopilot. The launch counts as complete at that moment "
                           "(missions waiting for it go on, the bay is free again). "
                           "In multiplayer this gives the player control of the ship inside the "
                           "bay at once; servers that forbid it need their own check."),
        DecompExtended::Float("Launch", "ring_exit_throttle", &s_RingExitThrottle, 1.0f,
                            DecompExtended::SIDE_BOTH, "fraction of full throttle",
                            "Throttle a ship has when its launch from a docking ring ends.")
            .Range(0.0, 1.0),
        DecompExtended::Float("JumpGate", "arrival_glide_per_second", &s_ArrivalGlidePerSecond,
                            2000.0f, DecompExtended::SIDE_BOTH, "m per s of jump-in time",
                            "Distance behind the arrival point, per second of the jump-in, from "
                            "which an arriving ship glides in, slowing to rest at the point.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_LaunchKeysRegistration(LAUNCH_KEYS);

    CEqObj* EqObjOrNull(CObject* obj)
    {
        return ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
    }
} // namespace

// A docking ring always launches from its second port.
// Retail: 0x062afda0
CLaunchAction::CLaunchAction(IObjRW* ship, CEqObj* baseObj, int dockPortIndex)
    : m_BaseObj(baseObj)
    , m_DockPortIndex(dockPortIndex)
    , m_LaunchElapsed(0.0f)
    , m_NoDockingCamera(false)
    , m_UpdateComplete(false)
    , m_LaunchOrient(1.0f, 0.0f, 0.0f,
                   0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f, 1.0f)
    , m_CoastDistance(0.0f)
{
    m_ShipWatcher.Set(ship);
    m_ExitPos = {0.0f, 0.0f, 0.0f};
    m_LaunchBackAxis = {0.0f, 0.0f, 0.0f};

    m_BaseType = m_BaseObj->GetType();
    if ((m_BaseType & OBJ_DOCKING_RING) != 0)
    {
        m_DockPortIndex = Archetype::DOCKING_RING_LAUNCH_PORT;
    }
}

// The behavior manager must not keep the callback.
// Retail: 0x062afec0
CLaunchAction::~CLaunchAction()
{
    IObjRW* ship = WatchedObject(m_ShipWatcher);

    if (ship == nullptr)
        return;

    IBehaviorManager* bm = GetBehaviorManager(ship);
    if (bm != nullptr)
    {
        bm->ClearDirectiveCallback(this);
    }
}

// The launch also counts as complete if the directive failed.
// Retail: 0x062b01f0
void CLaunchAction::OnDirectiveComplete(int completedBehavior, int directiveResult)
{
    (void)completedBehavior;
    (void)directiveResult;

    IObjRW* ship = WatchedObject(m_ShipWatcher);

    if (ship == nullptr)
    {
        return;
    }

    CObject* shipObject = const_cast<CObject*>(ship->Cobject());

    EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_NONE);

    ObjAffectOf(ship)->LaunchComplete(m_BaseObj->GetID());

    m_UpdateComplete = true;
}

// A physics controller moves the ship out of a ring, a launch directive out of a bay.
// Retail: 0x062aff80
void CLaunchAction::Start()
{
    IObjRW* ship = WatchedObject(m_ShipWatcher);

    CObject* shipObject = const_cast<CObject*>(ship->Cobject());

    if ((m_BaseType & OBJ_DOCKING_RING) == 0)
    {
        if ((m_BaseType & (OBJ_STATION | OBJ_CAPITAL)) == 0)
            return;

        pub::AI::CDirectiveLaunchOp op;
        op.LaunchObjectID = m_BaseObj->GetID();
        op.DockPortIndex = m_DockPortIndex;
        op.TerminalType = TERM_BERTH;

        IBehaviorManager* bm = GetBehaviorManager(ship);
        if (bm == nullptr)
            return;

        if (s_ManualLaunch)
        {
            OnDirectiveComplete(BEHAVIOR_LAUNCH, 0);
            return;
        }

        bm->SetDirectiveCallback(this);

        // The launch behavior needs the AI tick.
        EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_SCRIPTED_LAUNCH);

        IDirectiveInfo dir;
        dir.Kind = DIRECTIVE_INFO_BEHAVIOR;
        dir.Priority = (pub::AI::DirectivePriority)op.Priority;
        dir.BehaviorID = BEHAVIOR_LAUNCH;

        bm->SetCurrentDirective(dir, &op);
        return;
    }

    shipObject->EnableCollisionsR(false);

    EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_ALL);

    ObjAffectOf(ship)->SetThrottle(0.0f);

    m_BaseObj->LaunchPos(m_ExitPos, m_LaunchOrient, m_DockPortIndex);

    // The hpmount of the ship goes to the exit, not its origin.
    Vector forward{-m_LaunchOrient.e[0][2], -m_LaunchOrient.e[1][2], -m_LaunchOrient.e[2][2]};
    m_ExitPos.x += forward.x * RING_EXIT_DISTANCE;
    m_ExitPos.y += forward.y * RING_EXIT_DISTANCE;
    m_ExitPos.z += forward.z * RING_EXIT_DISTANCE;

    Vector mountPos;
    HardpointPosition(shipObject->GetIndex(), "hpmount", &mountPos, nullptr);

    m_ExitPos.x += shipObject->GetPosition().x - mountPos.x;
    m_ExitPos.y += shipObject->GetPosition().y - mountPos.y;
    m_ExitPos.z += shipObject->GetPosition().z - mountPos.z;

    m_LaunchBackAxis = Vector{m_LaunchOrient.e[0][2], m_LaunchOrient.e[1][2], m_LaunchOrient.e[2][2]};

    m_CoastDistance = LaunchActionVars::LAUNCH_COAST_TIME * LAUNCH_SPEED;

    PhySys::CController::Register(this, shipObject);

    Archetype::CEqObjArchetype* arch = static_cast<Archetype::CEqObjArchetype*>(m_BaseObj->GetArchetype());
    m_NoDockingCamera = !arch->DockingCamera;
}

// A launch from a ring ends by time, one from a bay with the callback.
// Retail: 0x062b0270
bool CLaunchAction::Update(float /*dt*/)
{
    IObjRW* ship = WatchedObject(m_ShipWatcher);

    if (ship == nullptr)
    {
        return false;
    }

    if ((m_BaseType & OBJ_DOCKING_RING) == 0)
    {
        return !m_UpdateComplete;
    }

    if (!m_NoDockingCamera)
    {
        m_UpdateComplete = ((double)m_LaunchElapsed >=
                           (double)LaunchActionVars::LAUNCH_COAST_TIME +
                           LaunchActionVars::LAUNCH_DECEL_TIME);

        if (m_UpdateComplete)
        {
            ObjAffectOf(ship)->SetThrottle(s_RingExitThrottle);

            CObject* launchingShip = const_cast<CObject*>(ship->Cobject());

            float const scale = -LAUNCH_SPEED;
            Vector delta{ launchingShip->GetOrientation().e[0][2] * scale,
                          launchingShip->GetOrientation().e[1][2] * scale,
                          launchingShip->GetOrientation().e[2][2] * scale };
            PhySys::AddToVelocity(launchingShip, delta);
        }
    }

    if (!m_UpdateComplete)
    {
        // Without a docking camera the next physics step puts the ship at the exit.
        PhySys::CController::Wakeup();
        return !m_UpdateComplete;
    }

    CObject* shipObject = const_cast<CObject*>(ship->Cobject());

    if (!SinglePlayer() && ship->IsPlayer())
    {
        Matrix orient = ship->GetTransform().rotation;

        double angle = RandomLaunchAngle();
        float cos = X87CosF(angle);
        double sin = X87Sin(angle);
        for (unsigned row = 0; row < 3; ++row)
        {
            float x = orient.e[row][0];
            float z = orient.e[row][2];
            orient.e[row][0] = (float)((double)cos * x - sin * z);
            orient.e[row][2] = (float)((double)cos * z + x * sin);
        }

        angle = RandomLaunchAngle();
        cos = X87CosF(angle);
        sin = X87Sin(angle);
        for (unsigned row = 0; row < 3; ++row)
        {
            float y = orient.e[row][1];
            float z = orient.e[row][2];
            orient.e[row][1] = (float)(sin * z + (double)cos * y);
            orient.e[row][2] = (float)((double)cos * z - y * sin);
        }

        Vector center = ship->GetCenterOfMass();
        shipObject->BeamObject(center, orient, false);
    }

    shipObject->EnableCollisionsR(true);

    EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_NONE);

    ObjAffectOf(ship)->LaunchComplete(m_BaseObj->GetID());

    // Again, because LaunchComplete gives control back.
    ObjAffectOf(ship)->SetThrottle(s_RingExitThrottle);

    IBehaviorManager* bm = GetBehaviorManager(ship);
    if (bm != nullptr)
    {
        bm->UpdateCurrentBehaviorThrottle(s_RingExitThrottle);
    }

    return !m_UpdateComplete;
}

// The ship slows down to 80 m/s in 2.5 s and keeps this speed for 0.5 s. Distances are measured
// back from the exit.
// Retail: 0x062b0560
void CLaunchAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    float const dt = eventSim->delta_time;
    if (m_BaseType == OBJ_DOCKING_RING)
    {
        m_LaunchElapsed += dt;
    }

    IObjRW* watched = WatchedObject(m_ShipWatcher);
    if (watched == nullptr)
    {
        return;
    }

    CObject* shipObject = const_cast<CObject*>(watched->Cobject());

    if (m_NoDockingCamera)
    {
        shipObject->BeamObject(m_ExitPos, m_LaunchOrient, false);
        m_UpdateComplete = true;
        return;
    }

    double distanceBehind;
    float const decel = LaunchActionVars::LAUNCH_DECEL_TIME;
    float const coast = LaunchActionVars::LAUNCH_COAST_TIME;
    if (m_LaunchElapsed < decel)
    {
        double const remaining = (double)decel - m_LaunchElapsed;
        double const frac = remaining / decel;
        distanceBehind = ((double)RING_EXIT_DISTANCE * frac * frac + (double)LAUNCH_SPEED * remaining) +
            m_CoastDistance;
    }
    else
    {
        distanceBehind = (((double)coast + decel - m_LaunchElapsed) / coast) * m_CoastDistance;
    }

    // The position of the ship depends on this rounding.
    float const stepY = (float)(distanceBehind * m_LaunchBackAxis.y);
    float const stepZ = (float)(distanceBehind * m_LaunchBackAxis.z);
    Vector interpPos;
    interpPos.x = (float)(distanceBehind * m_LaunchBackAxis.x + m_ExitPos.x);
    interpPos.y = stepY + m_ExitPos.y;
    interpPos.z = stepZ + m_ExitPos.z;

    shipObject->BeamObject(interpPos, m_LaunchOrient, false);
}

// A multiplayer client needs the first position before the controller runs: 240 m behind the launch
// point, or without a docking camera at the exit, 150 m ahead of it.
Vector LaunchPathStart(CEqObj const& launchObj, Vector const& shipPos, Matrix const& shipOrient)
{
    if ((launchObj.GetType() & OBJ_DOCKING_RING) == 0)
        return shipPos;

    float distanceBehind = -RING_EXIT_DISTANCE;
    if (launchObj.Eqobjarch()->DockingCamera)
        distanceBehind = LAUNCH_SPEED * (LaunchActionVars::LAUNCH_DECEL_TIME +
                                         LaunchActionVars::LAUNCH_COAST_TIME);

    // The ship flies along -z.
    return {shipPos.x + shipOrient.e[0][2] * distanceBehind,
            shipPos.y + shipOrient.e[1][2] * distanceBehind,
            shipPos.z + shipOrient.e[2][2] * distanceBehind};
}

CJumpInAction::CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
    : m_JumpElapsed(0.0f)
    , m_JumpDuration(duration)
    , m_JumpApproachDistance(duration * s_ArrivalGlidePerSecond)
    , m_JumpOrient(orient)
    , m_JumpPos(pos)
    , m_JumpComplete(false)
{
    m_ShipWatcher.Set(jumpObj);

    IObjRW* const watched = WatchedObject(m_ShipWatcher);
    CObject* target = const_cast<CObject*>(watched->Cobject());

    CShip* targetShip = ObjectCast<CShip>(target, CObject::CLASS_SHIP);
    targetShip->EnableCollisionsR(false);
    targetShip->SetThrottle(0.0f);

    targetShip->BeamObject(pos, orient, false);
    PhySys::CController::Register(this, targetShip);
}

// Retail: 0x062b2f30
CJumpInAction::~CJumpInAction()
{
    IObjRW* const watched = WatchedObject(m_ShipWatcher);
    if (watched != nullptr)
    {
        CObject* target = const_cast<CObject*>(watched->Cobject());
        if (target != nullptr)
        {
            target->EnableCollisionsR(true);
        }
    }

    PhySys::CController::UnRegister(this);
}

// The controller must stay awake until the arrival.
// Retail: 0x062afd80
bool CJumpInAction::Update(float /*dt*/)
{
    if (!m_JumpComplete)
    {
        PhySys::CController::Wakeup();
    }
    return !m_JumpComplete;
}

// The ship slows down on its way to the arrival point. The last step sets the exact position.
// Retail: 0x062afbe0
void CJumpInAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    IObjRW* watched = WatchedObject(m_ShipWatcher);

    if (watched == nullptr)
    {
        m_JumpComplete = true;
        return;
    }

    CObject* target = const_cast<CObject*>(watched->Cobject());
    CShip* targetShip = ObjectCast<CShip>(target, CObject::CLASS_SHIP);

    double const elapsed = (double)m_JumpElapsed + eventSim->delta_time;
    m_JumpElapsed = (float)elapsed;

    if (!(elapsed >= m_JumpDuration))
    {
        double const timeLeft = ((double)m_JumpDuration - elapsed) / m_JumpDuration;
        double distanceFraction = timeLeft * timeLeft;
        if (distanceFraction > 1.0)
            distanceFraction = 1.0;
        else if (distanceFraction < 0.0)
            distanceFraction = 0.0;
        double const distanceBehind = distanceFraction * m_JumpApproachDistance;

        // The position of the ship depends on this rounding.
        float const offsetX = (float)(m_JumpOrient.e[0][2] * distanceBehind);
        float const offsetZ = (float)(m_JumpOrient.e[2][2] * distanceBehind);
        Vector interpPos;
        interpPos.x = offsetX + m_JumpPos.x;
        interpPos.y = (float)(m_JumpOrient.e[1][2] * distanceBehind + m_JumpPos.y);
        interpPos.z = offsetZ + m_JumpPos.z;
        targetShip->BeamObject(interpPos, m_JumpOrient, false);
        return;
    }

    m_JumpComplete = true;
    targetShip->BeamObject(m_JumpPos, m_JumpOrient, false);
    targetShip->SetThrottle(0.0f);

    IObjDB* objDB = targetShip->GetObjectDatabase();
    if (objDB == nullptr)
        return;
    Universe::ISystem const* system = objDB->GetZoneDB();
    if (system == nullptr)
        return;
    unsigned const systemID = system->GetID();
    ObjAffectOf(watched)->JumpInComplete(systemID);
}
