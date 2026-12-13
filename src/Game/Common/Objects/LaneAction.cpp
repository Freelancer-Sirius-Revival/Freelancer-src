// CLaneAction: the controller that carries a ship through a trade lane between two rings.
//
// Declared in LaneAction.h. Builds the transform of each ring, approaches the entrance,
// projects the traveller onto the lane segment and hops from ring to ring until the exit.
//
// Retail: Common.dll, class LaneAction.

#include "Common/Equip.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include "Common/Object.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "ivp_physics/ivp_controller.h"
#include "Math/X87Trig.h"

#include <math.h>
#include <string.h>
#include "LaneAction.h"

// Helpers local to this file.
namespace
{
    // The defaults of the [TradeLane] keys of decomp_extended.ini below.
    constexpr float LANE_TOP_SPEED = 2500.0f;
    constexpr double LANE_SPIN_UP_RATE = 0.125;
    constexpr float LANE_LAST_LEG_END_SPEED = 400.0f;

    // The lane's full speed; m_TransitRamp is the fraction of it the traveller moves at.
    float s_LaneTopSpeed = LANE_TOP_SPEED;
    // The part of the full speed the ramp gains per second after the traveller entered.
    double s_LaneSpinUpRate = LANE_SPIN_UP_RATE;
    // The speed the last leg slows to.
    float s_LaneLastLegEndSpeed = LANE_LAST_LEG_END_SPEED;
    // The part of the ramp the last leg loses: 1 - s_LaneLastLegEndSpeed / s_LaneTopSpeed.
    double s_LaneLastLegRampDrop = 1.0 - (double)LANE_LAST_LEG_END_SPEED / LANE_TOP_SPEED;

    // The speed the leaving ramp ends at when the traveller joined the lane at its first ring.
    constexpr float LANE_RING_EXIT_SPEED = 80.0f;

    // The part of the ramp target the leaving ramp's fall subtracts: per second the ramp falls
    // by (ramp at the exit - target * s_LaneExitRampFactor).
    double s_LaneExitRampFactor = 0.4;

    // Derives s_LaneLastLegRampDrop again after decomp_extended.ini has set a lane key.
    void UpdateLaneRampDrop()
    {
        s_LaneLastLegRampDrop = 1.0 - (double)s_LaneLastLegEndSpeed / s_LaneTopSpeed;
    }

    const DecompExtended::Key LANE_KEYS[] = {
        DecompExtended::Float("TradeLane", "travel_speed", &s_LaneTopSpeed, LANE_TOP_SPEED,
                            DecompExtended::SIDE_BOTH, "m/s",
                            "Speed of a ship in a trade lane once it has spun up.")
            .AtLeast(1.0),
        DecompExtended::Double("TradeLane", "spin_up_rate", &s_LaneSpinUpRate, LANE_SPIN_UP_RATE,
                             DecompExtended::SIDE_BOTH, "1/s",
                             "Part of the travel speed a ship gains per second after it entered "
                             "the lane.")
            .AtLeast(0.001),
        DecompExtended::Float("TradeLane", "last_leg_end_speed", &s_LaneLastLegEndSpeed,
                            LANE_LAST_LEG_END_SPEED, DecompExtended::SIDE_BOTH, "m/s",
                            "Speed a ship slows to over the last leg before the exit ring.")
            .AtLeast(0.0),
        DecompExtended::Double("TradeLane", "exit_ramp_factor", &s_LaneExitRampFactor, 0.4,
                             DecompExtended::SIDE_BOTH, "factor",
                             "Shapes the slow-down after the exit ring: per second the speed "
                             "falls by the speed at the exit minus this times the end speed "
                             "(parts of the travel speed). 1 or less keeps the fall positive, so "
                             "the slow-down always ends.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_LaneKeysRegistration(LANE_KEYS, UpdateLaneRampDrop);

    // out = MatrixToQuaternion(in) through the 3D math engine (no null test); returns &out.
    // Retail: 0x0628b070
    Quaternion* MatrixToQuaternionViaMathEngine(Quaternion& out, Matrix const& in)
    {
        CI3DMathEngine* math = Acquire3DMathEngine();
        math->MatrixToQuaternion(out, in);
        return &out;
    }
} // namespace

// The original re-derives the watched traveller at every use; TradelaneObj() is that
// expression, and nothing between two uses changes it.
IObjRW* CLaneAction::TradelaneObj() const
{
    return WatchedObject(m_TradelaneObjWatcher);
}

// Choose a direction from the first pair of rings and take control of the traveller.
// Retail: 0x062c1220
CLaneAction::CLaneAction(IObjInspect const* inEntranceRing, IObjInspect const* inExitRing, IObjRW* inTradelaneObj,
                       bool fastExit, float inSpeed)
{
    // The original leaves the captured pose (filled by InitializeApproach) unwritten; here it
    // starts at zero.
    m_CapturedShipPos = Vector{ 0.0f, 0.0f, 0.0f };
    memset(&m_CapturedShipOrient, 0, sizeof(m_CapturedShipOrient));

    // The ring slots are left for BuildRingTransform.
    MatrixSetIdentity(m_LegStartXform.Orient);
    m_LegStartXform.Pos = Vector{ 0.0f, 0.0f, 0.0f };
    MatrixSetIdentity(m_LegEndXform.Orient);
    m_LegEndXform.Pos = Vector{ 0.0f, 0.0f, 0.0f };
    TransformSetIdentity(m_LanePose);

    m_TradelaneObjWatcher.Set(inTradelaneObj);

    m_EntranceRing = inEntranceRing;
    m_ExitRing = inExitRing;

    // Set only when the ring after the entrance ring is the exit ring. No null tests.
    m_Forward = 1;
    unsigned nextRingID = 0;
    m_EntranceRing->TraverseRings(nextRingID, true);
    if (nextRingID != m_ExitRing->GetID())
        m_Forward = 0;

    BuildRingTransform(m_EntranceRing, m_LegStartXform);
    BuildRingTransform(m_ExitRing, m_LegEndXform);

    m_FastExit = fastExit ? 1 : 0;
    m_Speed = inSpeed;
    m_LaneState = LANE_STOPPED;
    m_TurnOnExit = 0;
    m_TransitElapsed = 0.0f;
    m_TransitRamp = 0.0f;
    m_TransitRampTarget = 0.0f;
    m_ExitRampStart = 0.0f;

    InitializeApproach();
}

// Retail: 0x062c1420
CLaneAction::~CLaneAction()
{
    // Member and base destructors only.
}

// ActionDB owns the action until the physics controller stops it.
// Retail: 0x062c13f0
bool CLaneAction::Update(float dt)
{
    (void)dt;
    return m_LaneState != LANE_STOPPED;
}

// Retail: 0x062c2300
void CLaneAction::RequestExit()
{
    m_TurnOnExit = 1;
    m_LaneState = LANE_LEAVING;
}

// Restore control, collisions and full throttle even when the stop notification is skipped.
// Retail: 0x062c2350
void CLaneAction::Stop(char skipStopTradelane)
{
    if (m_LaneState == LANE_STOPPED)
        return;

    m_LaneState = LANE_STOPPED;
    PhySys::CController::UnRegister(this);

    if (m_TradelaneObjWatcher.Target() != nullptr)
    {
        IObjRW* const rw = TradelaneObj();
        if (rw != nullptr)
        {
            // The CEqObj narrowing is used without a further test.
            CObject* const obj = const_cast<CObject*>(rw->Cobject());
            CEqObj* const eq = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
            eq->SetControlExclusion(0);
            eq->EnableCollisionsR(true);

            if (skipStopTradelane == 0)
                rw->StopTradelane();

            (void)rw->Cobject();               // result dropped
            rw->SetThrottle(1.0f);
        }
    }
    m_LaneState = LANE_STOPPED;
}

// Use the right hardpoint orientation in both directions, reversing it for the left lane.
// Retail: 0x062c1880
void CLaneAction::BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform)
{
    // As in the original, the traveller's GetOrientation is called and its result dropped.
    (void)TradelaneObj()->GetOrientation();

    outXform.Ring = ring;

    Vector hpPos;
    Matrix hpRightOrient;
    ring->GetHardpoint("HpRightLane", &hpPos, &hpRightOrient);
    outXform.Pos = hpPos;

    if (m_Forward != 0)
    {
        outXform.Orient = hpRightOrient;
        return;
    }

    // HpLeftLane supplies only the position; the right-lane orientation is turned by pi about
    // its own Y axis, so the travel direction is the exact reverse of the right lane's also on a
    // ring that is pitched or rolled.
    Matrix hpLeftOrient;
    ring->GetHardpoint("HpLeftLane", &hpPos, &hpLeftOrient);
    outXform.Pos = hpPos;

    // Float pi widened to double, not M_PI; cos and sin each rounded to float.
    double const angle = PI_FLOAT;
    float const cosA = X87CosF(angle);
    float const sinA = X87SinF(angle);
    Matrix const rotY(cosA, 0.0f, sinA,
                      0.0f, 1.0f, 0.0f,
                      -sinA, 0.0f, cosA);

    // No null test on the math engine.
    Matrix turned;
    Acquire3DMathEngine()->MulMatrix(turned, hpRightOrient, rotY);
    outXform.Orient = turned;
}

// Set the speed ramp, suspend collisions and capture the starting pose for the entry blend.
// Retail: 0x062c1490
void CLaneAction::InitializeApproach()
{
    if (m_FastExit != 0)
    {
        // LANE_CRUISE, or LANE_LAST_LEG when the exit ring has no ring after it.
        m_LaneState = LANE_CRUISE;
        unsigned nextRingID = 0;
        m_LegEndXform.Ring->TraverseRings(nextRingID, m_Forward != 0);
        if (nextRingID == 0)
        {
            m_LaneState = LANE_LAST_LEG;
        }

        m_TransitRamp = 1.0f;
        m_TransitElapsed = 3.0f;
        m_TransitRampTarget = LANE_RING_EXIT_SPEED / s_LaneTopSpeed;
    }
    else
    {
        // LANE_SPIN_UP: the traveller's speed / s_LaneTopSpeed through the fast inverse-square-root
        // length, written out.
        m_LaneState = LANE_SPIN_UP;

        Vector const vel = TradelaneObj()->GetVelocity();   // no null test

        // speedSq stays unrounded; only its float image seeds the guess.
        double const speedSq = ((double)vel.x * vel.x + (double)vel.y * vel.y) + (double)vel.z * vel.z;
        float const speedSqImage = (float)speedSq;
        int bits = BitCast<int>(speedSqImage);
        bits = 0x5f3759df - (bits >> 1);
        float const guess = BitCast<float>(bits);
        // One rounding into each of m_TransitRampTarget and m_TransitRamp.
        double const refine = 1.5 - (((double)guess * guess) * speedSq) * 0.5;
        double const ramp = ((speedSq / (double)s_LaneTopSpeed) * refine) * guess;
        m_TransitRampTarget = (float)ramp;
        m_TransitRamp = (float)ramp;
    }

    IObjRW* const traveller = TradelaneObj();

    // No null tests on the Cobject() result or the CEqObj narrowing.
    CObject* const travellerObj = const_cast<CObject*>(traveller->Cobject());
    travellerObj->EnableCollisionsR(false);
    CEqObj* const travellerEq = ObjectCast<CEqObj>(travellerObj, CObject::CLASS_EQ_OBJ);
    travellerEq->SetControlExclusion(3);
    PhySys::CController::Register(this, travellerObj);

    Quaternion quatOut{};
    MatrixToQuaternionViaMathEngine(quatOut, traveller->GetTransform().rotation);
    m_CapturedShipOrient = quatOut;

    m_CapturedShipPos = traveller->GetPosition();
}

// Leave progress unclamped so the controller can detect when the ship passes a ring.
// Retail: 0x062c1660
void CLaneAction::ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult)
{
    // No null test on the traveller. delta is rounded per component; its length
    // (sum z, y, x) is tested unrounded and divided by as a float.
    Vector const objPos = TradelaneObj()->GetPosition();

    Vector const delta{ b.Pos.x - a.Pos.x, b.Pos.y - a.Pos.y, b.Pos.z - a.Pos.z };
    double const segLenUnrounded =
        sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);
    float const segLen = (float)segLenUnrounded;

    // Unordered takes the degenerate branch.
    if (!(segLenUnrounded > 1e-05))
    {
        *outProgress = 0.0f;
        outResult->translation = a.Pos;
        outResult->rotation = a.Orient;
        return;
    }

    // As in the original, the length is computed again; the reciprocal stays unrounded.
    double const invLen =
        1.0 / sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);
    Vector const dir{ (float)(delta.x * invLen), (float)(delta.y * invLen), (float)(delta.z * invLen) };

    Vector const rel{ objPos.x - a.Pos.x, objPos.y - a.Pos.y, objPos.z - a.Pos.z };

    // Both sums z, y, x, unrounded; progress rounded once.
    double const dot = ((double)dir.z * rel.z + (double)dir.y * rel.y) + (double)rel.x * dir.x;
    double const dirLenSq = ((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x;
    double const along = dot / dirLenSq;
    *outProgress = (float)(along / segLen);

    Vector const scaled{ (float)(dir.x * along), (float)(dir.y * along), (float)(dir.z * along) };
    outResult->translation = Vector{ scaled.x + a.Pos.x, scaled.y + a.Pos.y, scaled.z + a.Pos.z };
    outResult->rotation = a.Orient;
}

// Advance one physics step along the lane, applying formation offsets and the entry blend.
// Retail: 0x062c19d0
void CLaneAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    if (m_TradelaneObjWatcher.Target() == nullptr || TradelaneObj() == nullptr || m_LaneState == LANE_DONE)
    {
        Stop(0);
        return;
    }

    // The full transform, read by the formation-leader check below.
    Transform const snapshot = TradelaneObj()->GetTransform();

    float const dt = eventSim->delta_time;
    m_TransitElapsed = m_TransitElapsed + dt;

    // The original also builds an identity transform on the stack that nothing reads.

    float progress = 0.0f;

    if (m_LaneState == LANE_LEAVING)
    {
        // Exiting: the lane pose follows the traveller's own transform.
        m_LanePose = TradelaneObj()->GetTransform();

        if (m_ExitRampStart == 0.0f)
        {
            m_ExitRampStart = m_TransitRamp;
        }

        if (m_TurnOnExit != 0)
        {
            // A yaw of dt * -0.56; cos rounded to float, sin not.
            double const angle = (double)dt * -0.56;
            float const cosA = X87CosF(angle);
            double const sinA = X87Sin(angle);
            Matrix turn(1.0f, 0.0f, 0.0f,
                        0.0f, 1.0f, 0.0f,
                        0.0f, 0.0f, 1.0f);
            for (int row = 0; row < 3; ++row)
            {
                float const c0 = turn.e[row][0];
                float const c2 = turn.e[row][2];
                turn.e[row][0] = (float)((double)cosA * c0 - sinA * c2);
                turn.e[row][2] = (float)((double)c0 * sinA + (double)cosA * c2);
            }

            // No null test on the math engine.
            Matrix turned;
            Acquire3DMathEngine()->MulMatrix(turned, turn, m_LanePose.rotation);
            m_LanePose.rotation = turned;
        }

        // The unrounded value is compared; greater or unordered goes on.
        double const newRamp =
            (double)m_TransitRamp -
            ((double)m_ExitRampStart - (double)m_TransitRampTarget * s_LaneExitRampFactor) * dt;
        m_TransitRamp = (float)newRamp;

        if (newRamp <= (double)m_TransitRampTarget)
        {
            m_TransitRamp = m_TransitRampTarget;
            m_LaneState = LANE_DONE;
            Stop(0);
            return;
        }
    }
    else
    {
        ProjectOntoSegment(m_LegStartXform, m_LegEndXform, &progress, &m_LanePose);
    }

    // A damaged leg-end ring (health != 1.0f, NaN included) forces an exit once the traveller is
    // half way.
    if (m_LegEndXform.Ring != nullptr)
    {
        float health = 1.0f;
        m_LegEndXform.Ring->GetStatus(health);

        if (health != 1.0f && (double)progress >= 0.5)
        {
            if (TradelaneObj()->IsPlayer())
            {
                TradelaneObj()->PlayShipVoice(SHIP_VOICE_TRADE_LANE_DISRUPTED, 0);
            }

            m_TurnOnExit = 1;
            m_LaneState = LANE_LEAVING;
            return;
        }
    }

    if (m_LaneState == LANE_SPIN_UP || m_LaneState == LANE_CRUISE || m_LaneState == LANE_LAST_LEG)
    {
        // Ring hop; unordered skips.
        if (progress >= 1.0f)
        {
            // No null test on the CSimple narrowing.
            CObject const* const resolved = TradelaneObj()->Cobject();
            CSimple const* const simple = ObjectCast<CSimple>(resolved, CObject::CLASS_SIMPLE);
            IObjDB* const objDB = simple->GetObjectDatabase();

            if (objDB != nullptr)
            {
                // The end frame becomes the start frame whatever the answer.
                unsigned nextRingID = 0;
                m_LegEndXform.Ring->TraverseRings(nextRingID, m_Forward != 0);
                m_LegStartXform = m_LegEndXform;

                if (nextRingID != 0)
                {
                    BuildRingTransform(objDB->FindByID(&nextRingID), m_LegEndXform);

                    progress = (float)fmod((double)progress, 1.0);

                    if (m_LaneState != LANE_LAST_LEG)
                    {
                        unsigned afterNextID = nextRingID;
                        m_LegEndXform.Ring->TraverseRings(afterNextID, m_Forward != 0);
                        if (afterNextID == 0)
                            m_LaneState = LANE_LAST_LEG;
                    }
                }
                else
                {
                    m_LegEndXform.Ring = nullptr;
                    m_LaneState = LANE_LEAVING;
                }
            }
        }

        // A formation leader other than the traveller gives the formation offset; otherwise a
        // non-player with a follow leader gives the follow offset.
        IObjRW* formationLeader = nullptr;
        TradelaneObj()->GetFormationLeader(formationLeader);

        bool haveOffset = false;
        Vector offset{ 0.0f, 0.0f, 0.0f };
        if (formationLeader != nullptr && formationLeader != TradelaneObj())
        {
            TradelaneObj()->GetFormationOffset(offset);
            haveOffset = true;
        }
        else if (!TradelaneObj()->IsPlayer())
        {
            IObjRW* followLeader = nullptr;
            TradelaneObj()->GetFollowLeader(followLeader);
            if (followLeader != nullptr)
            {
                TradelaneObj()->GetFollowOffset(offset);
                haveOffset = true;
            }
        }

        if (haveOffset)
        {
            // No null test on the math engine.
            offset.z = 0.0f;
            Vector rotated{ 0.0f, 0.0f, 0.0f };
            Acquire3DMathEngine()->Rotate(rotated, m_LanePose, offset);
            m_LanePose.translation.x = rotated.x + m_LanePose.translation.x;
            m_LanePose.translation.y = rotated.y + m_LanePose.translation.y;
            m_LanePose.translation.z = rotated.z + m_LanePose.translation.z;
        }

        // In multiplayer, follow a leader out of the lane when its forward projection
        // is less than 500 metres ahead of the traveller.
        if (!SinglePlayer() && formationLeader != nullptr && formationLeader != TradelaneObj())
        {
            bool leaderInLane = true;
            formationLeader->IsUsingTradelane(&leaderInLane);

            if (!leaderInLane)
            {
                Vector forward{ -snapshot.rotation.e[0][2], -snapshot.rotation.e[1][2], -snapshot.rotation.e[2][2] };
                Vector const& leaderPos = formationLeader->GetPosition();

                // Length unrounded; each component rounded.
                double const invLen = 1.0 / sqrt(((double)forward.x * forward.x + (double)forward.y * forward.y)
                                                 + (double)forward.z * forward.z);
                forward.x = (float)(forward.x * invLen);
                forward.y = (float)(forward.y * invLen);
                forward.z = (float)(forward.z * invLen);

                // Retail's sum orders, unrounded.
                double const leaderAlong = ((double)forward.y * leaderPos.y + (double)forward.z * leaderPos.z)
                                           + (double)forward.x * leaderPos.x;
                double const selfAlong = ((double)snapshot.translation.x * forward.x
                                          + (double)forward.z * snapshot.translation.z)
                                         + (double)forward.y * snapshot.translation.y;

                // Unordered does not exit.
                if (selfAlong + -leaderAlong > -500.0)
                {
                    m_LaneState = LANE_LEAVING;
                    return;
                }
            }
        }
    }

    // Speed schedule.
    if (m_LaneState == LANE_SPIN_UP)
    {
        // The unrounded sum is compared (unordered stays in LANE_SPIN_UP).
        double const ramped = (double)dt * s_LaneSpinUpRate + m_TransitRamp;
        m_TransitRamp = (float)ramped;
        if (ramped >= 1.0)
        {
            m_LaneState = LANE_CRUISE;
            m_TransitRamp = 1.0f;
        }
    }
    else if (m_LaneState == LANE_CRUISE)
    {
        m_TransitRamp = 1.0f;
    }
    else if (m_LaneState == LANE_LAST_LEG)
    {
        // The ramp falls from 1 to s_LaneLastLegEndSpeed / s_LaneTopSpeed over the last leg.
        m_TransitRamp = (float)(1.0 - s_LaneLastLegRampDrop * progress);
    }

    // Advance along the lane pose's negative Z axis. x87: x and y are rounded before they are
    // added, z is added unrounded.
    float const laneSpeed = s_LaneTopSpeed * m_TransitRamp;
    double const advance = (double)laneSpeed * dt;
    float const dx = (float)(-m_LanePose.rotation.e[0][2] * advance);
    float const dy = (float)(-m_LanePose.rotation.e[1][2] * advance);
    double const dz = -m_LanePose.rotation.e[2][2] * advance;

    m_LanePose.translation.x = dx + m_LanePose.translation.x;
    m_LanePose.translation.y = dy + m_LanePose.translation.y;
    m_LanePose.translation.z = (float)(dz + m_LanePose.translation.z);
    m_CapturedShipPos.x = dx + m_CapturedShipPos.x;
    m_CapturedShipPos.y = dy + m_CapturedShipPos.y;
    m_CapturedShipPos.z = (float)(dz + m_CapturedShipPos.z);

    // For the first 3 s of LANE_SPIN_UP, blend from the captured pose.
    if (m_LaneState == LANE_SPIN_UP && m_TransitElapsed < 3.0)
    {
        CI3DMathEngine* const math = Acquire3DMathEngine();

        Quaternion laneQuat;
        math->MatrixToQuaternion(laneQuat, m_LanePose.rotation);

        float const blend = (float)((double)m_TransitElapsed * (1.0 / 3.0));

        Quaternion blended;
        math->QuatSlerp(blended, m_CapturedShipOrient,
                        laneQuat, blend);

        Matrix blendedRotation;
        math->QuaternionToMatrix(blendedRotation, blended);
        m_LanePose.rotation = blendedRotation;

        // x87: x keeps both products unrounded, y rounds the captured product, z rounds both.
        double const keep = 1.0 - blend;
        double const laneX = (double)blend * m_LanePose.translation.x;
        double const laneY = (double)blend * m_LanePose.translation.y;
        float const laneZ = (float)((double)blend * m_LanePose.translation.z);
        float const keepY = (float)(keep * m_CapturedShipPos.y);
        float const keepZ = (float)(keep * m_CapturedShipPos.z);
        m_LanePose.translation.x = (float)(keep * m_CapturedShipPos.x + laneX);
        m_LanePose.translation.y = (float)(keepY + laneY);
        m_LanePose.translation.z = keepZ + laneZ;
    }

    CObject* const committed = const_cast<CObject*>(TradelaneObj()->Cobject());
    if (committed != nullptr && IsObjectClass(committed, CObject::CLASS_SHIP))
    {
        static_cast<CShip*>(committed)->SetTradelaneSpeed(laneSpeed);
    }

    // Cobject() again, no null test.
    const_cast<CObject*>(TradelaneObj()->Cobject())->BeamObject(m_LanePose.translation, m_LanePose.rotation, true);
}
