// CLaunchAction and CJumpInAction: the controllers for a ship leaving a dock and for a ship
// arriving at a jump point.
//
// Also LaunchActionVars and LaunchPathStart (declared in Common/ActionDB.h). Declared in
// LaunchAction.h; shared helpers are in EquipInternal.h (namespace CmnCequip).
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

// Exported; see ActionDB.h.
namespace LaunchActionVars
{
    COMMON_API float const LAUNCH_COAST_TIME = 0.5f;
    COMMON_API float const LAUNCH_DECEL_TIME = 2.5f;
}

namespace
{
    constexpr float LAUNCH_SPEED = 80.0f;
    constexpr float RING_EXIT_DISTANCE = 150.0f;  // metres ahead of the launch point
    // The dock port a docking ring launches from, the second one.
    constexpr int DOCKING_RING_LAUNCH_PORT = 1;

    // Scatter multiplayer departures by up to 22.5 degrees on each axis.
    double RandomLaunchAngle()
    {
        float const fraction = (float)rand() / (RAND_MAX + 1.0f);
        return (double)fraction * (PI_FLOAT / 4.0f) - PI_FLOAT / 8.0f;
    }

    // The throttle a ship leaves a docking ring with (ship and behaviour manager).
    float s_RingExitThrottle = 1.0f;
    // Per second of jump-in time, how far behind the arrival point the jump-in glide starts.
    float s_ArrivalGlidePerSecond = 2000.0f;
    // A launch from a station or capital ship hands the ship to its pilot at once
    // ([Launch] manual_launch).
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

    // The `obj is a CEqObj ? obj : null` receiver of every CEqObj::SetControlExclusion call in
    // this file; the call itself is made through the possibly-null result.
    CEqObj* EqObjOrNull(CObject* obj)
    {
        return ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
    }
} // namespace

// Docking rings always launch from the second port.
// Retail: 0x062afda0
CLaunchAction::CLaunchAction(IObjRW* ship, CEqObj* baseObj, int dockPortIndex)
    : m_BaseObj(baseObj)
    , m_BaseType(0)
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
        m_DockPortIndex = DOCKING_RING_LAUNCH_PORT;
    }
}

// Clear the launch callback before the ship watcher goes away.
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

// Release control and report completion regardless of the directive result.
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

// Use a physics controller for docking rings and a launch directive for automatic bay exits.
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
            // No launch directive: the launch completes where the ship stands.
            OnDirectiveComplete(BEHAVIOR_LAUNCH, 0);
            return;
        }

        bm->SetDirectiveCallback(this);

        // The launch behavior still needs its AI tick to fly out of the bay.
        EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_SCRIPTED_LAUNCH);

        IDirectiveInfo dir;
        dir.Kind = DIRECTIVE_INFO_BEHAVIOR;
        dir.Priority = (pub::AI::DirectivePriority)op.Priority;
        dir.BehaviorID = BEHAVIOR_LAUNCH;

        bm->SetCurrentDirective(dir, &op);
        return;
    }

    // Immediate physical launch.
    shipObject->EnableCollisionsR(false);

    EqObjOrNull(shipObject)->SetControlExclusion(CONTROL_EXCLUSION_ALL);

    ObjAffectOf(ship)->SetThrottle(0.0f);

    m_BaseObj->LaunchPos(m_ExitPos, m_LaunchOrient, m_DockPortIndex);

    // Place HpMount at the exit, accounting for the offset from the ship origin.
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

// Finish ring launches after physics advances the path. Bay launches wait for a callback.
// Retail: 0x062b0270
bool CLaunchAction::Update(float /*dt*/)
{
    IObjRW* ship = WatchedObject(m_ShipWatcher);

    if (ship == nullptr)
    {
        m_UpdateComplete = true;
        return false;
    }

    if ((m_BaseType & OBJ_DOCKING_RING) == 0)
    {
        // AI-directive launch: done once OnDirectiveComplete fires.
        return !m_UpdateComplete;
    }

    if (!m_NoDockingCamera)
    {
        m_UpdateComplete = ((double)m_LaunchElapsed >=
                           (double)LaunchActionVars::LAUNCH_COAST_TIME +
                           LaunchActionVars::LAUNCH_DECEL_TIME);

        if (m_UpdateComplete)
        {
            // The final push follows the ship's current heading.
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
        // Without a docking camera the next physics tick places the ship at the exit.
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

    // Apply the exit throttle again after the launch notification hands back control.
    ObjAffectOf(ship)->SetThrottle(s_RingExitThrottle);

    IBehaviorManager* bm = GetBehaviorManager(ship);
    if (bm != nullptr)
    {
        bm->UpdateCurrentBehaviorThrottle(s_RingExitThrottle);
    }

    return !m_UpdateComplete;
}

// Measure back from the exit. The quadratic term falls to zero over 2.5 seconds,
// leaving the last half-second at a constant 80 m/s.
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

    // x87: the x product is added unrounded; the y and z products are rounded to float first.
    float const stepY = (float)(distanceBehind * m_LaunchBackAxis.y);
    float const stepZ = (float)(distanceBehind * m_LaunchBackAxis.z);
    Vector interpPos;
    interpPos.x = (float)(distanceBehind * m_LaunchBackAxis.x + m_ExitPos.x);
    interpPos.y = stepY + m_ExitPos.y;
    interpPos.z = stepZ + m_ExitPos.z;

    shipObject->BeamObject(interpPos, m_LaunchOrient, false);
}

// Multiplayer clients need the first pose before the physics controller runs.
// A camera launch starts 240 m behind the launch point and ends 150 m ahead.
// Without a camera the first pose is already at the exit.
Vector LaunchPathStart(CEqObj const& launchObj, Vector const& shipPos, Matrix const& shipOrient)
{
    if ((launchObj.GetType() & OBJ_DOCKING_RING) == 0)
        return shipPos;

    float distanceBehind = -RING_EXIT_DISTANCE;
    if (launchObj.Eqobjarch()->DockingCamera)
        distanceBehind = LAUNCH_SPEED * (LaunchActionVars::LAUNCH_DECEL_TIME +
                                         LaunchActionVars::LAUNCH_COAST_TIME);

    // Behind is the ship's z axis; the ship flies along -z.
    return {shipPos.x + shipOrient.e[0][2] * distanceBehind,
            shipPos.y + shipOrient.e[1][2] * distanceBehind,
            shipPos.z + shipOrient.e[2][2] * distanceBehind};
}

CJumpInAction::CJumpInAction(IObjRW* jumpObj, Vector const& pos, Matrix const& orient, float duration)
    : m_JumpElapsed(0.0f)
    , m_JumpDuration(0.0f)
    , m_JumpApproachDistance(0.0f)
    , m_JumpOrient(1.0f, 0.0f, 0.0f,
                 0.0f, 1.0f, 0.0f,
                 0.0f, 0.0f, 1.0f)
    , m_JumpComplete(false)
{
    m_JumpPos.x = 0.0f;
    m_JumpPos.y = 0.0f;
    m_JumpPos.z = 0.0f;

    m_ShipWatcher.Set(jumpObj);

    IObjRW* const watched = WatchedObject(m_ShipWatcher);
    CObject* target = const_cast<CObject*>(watched->Cobject());

    m_JumpPos = pos;
    m_JumpOrient = orient;
    m_JumpDuration = duration;
    m_JumpApproachDistance = duration * s_ArrivalGlidePerSecond;

    CShip* targetShip = ObjectCast<CShip>(target, CObject::CLASS_SHIP);
    targetShip->EnableCollisionsR(false);
    targetShip->SetThrottle(0.0f);

    targetShip->BeamObject(pos, orient, false);
    PhySys::CController::Register(this, targetShip);
}

// Restore collisions on the surviving ship before unregistering the jump controller.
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

// Keep the physics controller awake until it reports arrival or loses the ship.
// Retail: 0x062afd80
bool CJumpInAction::Update(float /*dt*/)
{
    if (!m_JumpComplete)
    {
        PhySys::CController::Wakeup();
    }
    return !m_JumpComplete;
}

// Slow the ship as it approaches the arrival point. Report arrival only after
// placing it at the exact destination on the final tick.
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

    // The float is stored; the unrounded sum feeds the compare and the ease.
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

        // x87: x and z are rounded before the add, y is not.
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
