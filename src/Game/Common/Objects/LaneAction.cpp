// LaneAction: the way of a ship through a trade lane. Retail: Common.dll, class LaneAction.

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

namespace
{
    constexpr float LANE_TOP_SPEED = 2500.0f;
    constexpr double LANE_SPIN_UP_RATE = 0.125;
    constexpr float LANE_LAST_LEG_END_SPEED = 400.0f;
    constexpr float LANE_INSTANT_EXIT_SPEED = 80.0f;
    constexpr double LANE_ALIGNMENT_SECONDS = 3.0;
    constexpr double LANE_EXIT_YAW_RATE = -0.56;  // radians per second
    constexpr double LANE_LEADER_EXIT_DISTANCE = 500.0;  // metres along the ship's heading
    constexpr double LANE_DISRUPTION_PROGRESS = 0.5;
    // In metres.
    constexpr double MIN_RING_SEGMENT_LENGTH = 1e-05;

    float s_LaneTopSpeed = LANE_TOP_SPEED;
    double s_LaneSpinUpRate = LANE_SPIN_UP_RATE;
    float s_LaneLastLegEndSpeed = LANE_LAST_LEG_END_SPEED;
    double s_LaneLastLegRampDrop = 1.0 - (double)LANE_LAST_LEG_END_SPEED / LANE_TOP_SPEED;
    double s_LaneExitRampFactor = 0.4;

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
                             "Braking after leaving the lane. Each second the speed falls by the "
                             "speed at the start of braking minus this factor times the target "
                             "speed, so higher values slow the ship more gradually.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_LaneKeysRegistration(LANE_KEYS, UpdateLaneRampDrop);
} // namespace

IObjRW* CLaneAction::TradelaneObj() const
{
    return WatchedObject(m_TradelaneObjWatcher);
}

// The first two rings give the direction.
// Retail: 0x062c1220
CLaneAction::CLaneAction(IObjInspect const* entranceRing, IObjInspect const* secondRing,
                         IObjRW const* traveller, bool midLane)
{
    m_EntryPathPos = Vector{ 0.0f, 0.0f, 0.0f };
    memset(&m_EntryOrient, 0, sizeof(m_EntryOrient));
    TransformSetIdentity(m_LanePose);

    m_TradelaneObjWatcher.Set(traveller);
    m_EntranceRingID = entranceRing->GetID();

    WorldObjectID nextRingID = NO_OBJECT_ID;
    entranceRing->TraverseRings(nextRingID, true);
    m_Forward = nextRingID == secondRing->GetID();

    BuildRingTransform(entranceRing, m_LegStartXform);
    SetLegEnd(secondRing);

    m_TurnOnExit = false;
    m_SecondsInLane = 0.0f;
    m_ExitStartFraction = 0.0f;

    InitializeApproach(midLane);
}

// Retail: 0x062c1420
CLaneAction::~CLaneAction()
{
}

// False after Stop, so that ActionDB deletes the action.
// Retail: 0x062c13f0
bool CLaneAction::Update(float dt)
{
    (void)dt;
    return m_LaneState != LANE_STOPPED;
}

// Retail: 0x062c2300
void CLaneAction::RequestExit()
{
    m_TurnOnExit = true;
    m_LaneState = LANE_LEAVING;
}

// Gives the ship back to its pilot at full throttle.
// Retail: 0x062c2350
void CLaneAction::Stop(bool skipStopTradelane)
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
            CObject* const obj = const_cast<CObject*>(rw->Cobject());
            CEqObj* const eq = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
            eq->SetControlExclusion(CONTROL_EXCLUSION_NONE);
            eq->EnableCollisionsR(true);

            if (!skipStopTradelane)
                rw->StopTradelane();

            rw->SetThrottle(1.0f);
        }
    }
    m_LaneState = LANE_STOPPED;
}

// The left lane has the orientation of the right hardpoint, turned around.
// Retail: 0x062c1880
void CLaneAction::BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform)
{
    outXform.RingID = ring->GetID();

    Vector hpPos;
    Matrix hpRightOrient;
    ring->GetHardpoint("HpRightLane", &hpPos, &hpRightOrient);
    outXform.Pos = hpPos;

    if (m_Forward)
    {
        outXform.Orient = hpRightOrient;
        return;
    }

    // Around the local y axis, so that it also works for pitched rings.
    Matrix hpLeftOrient;
    ring->GetHardpoint("HpLeftLane", &hpPos, &hpLeftOrient);
    outXform.Pos = hpPos;

    double const angle = PI_FLOAT;
    float const cosA = X87CosF(angle);
    float const sinA = X87SinF(angle);
    Matrix const rotY(cosA, 0.0f, sinA,
                      0.0f, 1.0f, 0.0f,
                      -sinA, 0.0f, cosA);

    outXform.Orient = MultiplyMatrices(hpRightOrient, rotY);
}

void CLaneAction::SetLegEnd(IObjInspect const* ring)
{
    m_LegEndRing.Set(static_cast<IObjRW const*>(ring));
    BuildRingTransform(ring, m_LegEndXform);
}

// Retail: 0x062c1490
void CLaneAction::InitializeApproach(bool midLane)
{
    if (midLane)
    {
        // The ship starts between two rings. The first leg can also be the last.
        m_LaneState = LANE_CRUISE;
        WorldObjectID nextRingID = NO_OBJECT_ID;
        WatchedObject(m_LegEndRing)->TraverseRings(nextRingID, m_Forward);
        if (nextRingID == NO_OBJECT_ID)
        {
            m_LaneState = LANE_LAST_LEG;
        }

        m_SpeedFraction = 1.0f;
        m_SecondsInLane = (float)LANE_ALIGNMENT_SECONDS;
        m_ExitTargetFraction = LANE_INSTANT_EXIT_SPEED / s_LaneTopSpeed;
    }
    else
    {
        // The ride starts and ends at the speed of the approach. The length comes from the fast
        // inverse square root.
        m_LaneState = LANE_SPIN_UP;
        Vector const vel = TradelaneObj()->GetVelocity();
        double const speedSq = ((double)vel.x * vel.x + (double)vel.y * vel.y) + (double)vel.z * vel.z;
        float const speedSqImage = (float)speedSq;
        int bits = BitCast<int>(speedSqImage);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        float const guess = BitCast<float>(bits);
        double const refine = 1.5 - (((double)guess * guess) * speedSq) * 0.5;
        double const approachFraction = ((speedSq / (double)s_LaneTopSpeed) * refine) * guess;
        m_ExitTargetFraction = (float)approachFraction;
        m_SpeedFraction = (float)approachFraction;
    }

    IObjRW const* const traveller = TradelaneObj();

    CObject* const travellerObj = const_cast<CObject*>(traveller->Cobject());
    travellerObj->EnableCollisionsR(false);
    CEqObj* const travellerEq = ObjectCast<CEqObj>(travellerObj, CObject::CLASS_EQ_OBJ);
    travellerEq->SetControlExclusion(CONTROL_EXCLUSION_FLIGHT);
    PhySys::CController::Register(this, travellerObj);

    Quaternion quatOut{};
    quatOut = MatrixToQuaternion(traveller->GetTransform().rotation);
    m_EntryOrient = quatOut;

    m_EntryPathPos = traveller->GetPosition();
}

// outProgress is 0 at a and 1 at b. A higher value means that the ship has passed b.
// Retail: 0x062c1660
void CLaneAction::ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b, float* outProgress, Transform* outResult)
{
    Vector const objPos = TradelaneObj()->GetPosition();

    Vector const delta{ b.Pos.x - a.Pos.x, b.Pos.y - a.Pos.y, b.Pos.z - a.Pos.z };
    double const segLenUnrounded =
        sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);
    float const segLen = (float)segLenUnrounded;

    // Both rings are at the same place.
    if (segLenUnrounded <= MIN_RING_SEGMENT_LENGTH)
    {
        *outProgress = 0.0f;
        outResult->translation = a.Pos;
        outResult->rotation = a.Orient;
        return;
    }

    double const invLen = 1.0 / segLenUnrounded;
    Vector const dir{ (float)(delta.x * invLen), (float)(delta.y * invLen), (float)(delta.z * invLen) };

    Vector const rel{ objPos.x - a.Pos.x, objPos.y - a.Pos.y, objPos.z - a.Pos.z };

    double const dot = ((double)dir.z * rel.z + (double)dir.y * rel.y) + (double)rel.x * dir.x;
    double const dirLenSq = ((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x;
    double const along = dot / dirLenSq;
    *outProgress = (float)(along / segLen);

    Vector const scaled{ (float)(dir.x * along), (float)(dir.y * along), (float)(dir.z * along) };
    outResult->translation = Vector{ scaled.x + a.Pos.x, scaled.y + a.Pos.y, scaled.z + a.Pos.z };
    outResult->rotation = a.Orient;
}

bool CLaneAction::StepLeaving(float dt)
{
    // From here on the ship flies along its own heading.
    m_LanePose = TradelaneObj()->GetTransform();

    if (m_ExitStartFraction == 0.0f)
        m_ExitStartFraction = m_SpeedFraction;

    if (m_TurnOnExit)
    {
        double const angle = (double)dt * LANE_EXIT_YAW_RATE;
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

        m_LanePose.rotation = MultiplyMatrices(turn, m_LanePose.rotation);
    }

    // The rate stays the same while the ship slows down.
    double const brakeRate = (double)m_ExitStartFraction - (double)m_ExitTargetFraction * s_LaneExitRampFactor;
    double const nextSpeedFraction = (double)m_SpeedFraction - brakeRate * dt;
    m_SpeedFraction = (float)nextSpeedFraction;

    if (nextSpeedFraction <= (double)m_ExitTargetFraction)
    {
        m_SpeedFraction = m_ExitTargetFraction;
        m_LaneState = LANE_DONE;
        Stop();
        return true;
    }
    return false;
}

void CLaneAction::AdvanceRingLeg(float& progress)
{
    CObject const* const resolved = TradelaneObj()->Cobject();
    CSimple const* const simple = ObjectCast<CSimple>(resolved, CObject::CLASS_SIMPLE);
    IObjDB* const objDB = simple->GetObjectDatabase();
    if (objDB == nullptr)
        return;

    WorldObjectID nextRingID = NO_OBJECT_ID;
    IObjRW const* const reachedRing = WatchedObject(m_LegEndRing);
    if (reachedRing != nullptr)
        reachedRing->TraverseRings(nextRingID, m_Forward);
    m_LegStartXform = m_LegEndXform;

    IObjRW const* const nextRing = nextRingID != NO_OBJECT_ID ? objDB->FindByID(&nextRingID) : nullptr;
    if (nextRing != nullptr)
    {
        SetLegEnd(nextRing);

        // The distance beyond the ring counts for the new leg.
        progress = (float)fmod((double)progress, 1.0);

        if (m_LaneState != LANE_LAST_LEG)
        {
            WorldObjectID afterNextID = nextRingID;
            nextRing->TraverseRings(afterNextID, m_Forward);
            if (afterNextID == NO_OBJECT_ID)
                m_LaneState = LANE_LAST_LEG;
        }
    }
    else
    {
        // The lane ends here.
        if (nextRingID != NO_OBJECT_ID)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: Tradelane ring 0x%08x has a %s that does not exist, 0x%08x; "
                    "the ship leaves the lane\n",
                    __FILE__, __LINE__, (unsigned int)m_LegStartXform.RingID, m_Forward ? "next_ring" : "prev_ring",
                    (unsigned int)nextRingID);
        }
        m_LegEndRing.Set(nullptr);
        m_LegEndXform.RingID = NO_OBJECT_ID;
        m_LaneState = LANE_LEAVING;
    }
}

void CLaneAction::ApplyFollowerLateralOffset(IObjRW*& outFormationLeader)
{
    // The place in a formation comes before the follow offset of an NPC.
    outFormationLeader = nullptr;
    TradelaneObj()->GetFormationLeader(outFormationLeader);

    bool haveOffset = false;
    Vector offset{ 0.0f, 0.0f, 0.0f };
    if (outFormationLeader != nullptr && outFormationLeader != TradelaneObj())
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

    if (!haveOffset)
        return;

    // Only the sideways offset: along the lane each ship has its own speed.
    offset.z = 0.0f;
    Vector rotated{ 0.0f, 0.0f, 0.0f };
    rotated = RotateVector(m_LanePose.rotation, offset);
    m_LanePose.translation += rotated;
}

bool CLaneAction::ShouldExitAfterLeader(Transform const& snapshot, IObjRW const* formationLeader) const
{
    // In multiplayer the ship follows its leader out of the lane, once the leader is less than 500
    // m ahead along the heading.
    if (SinglePlayer() || formationLeader == nullptr || formationLeader == TradelaneObj())
        return false;

    bool leaderInLane = true;
    formationLeader->IsUsingTradelane(&leaderInLane);
    if (leaderInLane)
        return false;

    Vector forward{ -snapshot.rotation.e[0][2], -snapshot.rotation.e[1][2], -snapshot.rotation.e[2][2] };
    Vector const& leaderPos = formationLeader->GetPosition();

    double const invLen = 1.0 / sqrt(((double)forward.x * forward.x + (double)forward.y * forward.y)
                                     + (double)forward.z * forward.z);
    forward.x = (float)(forward.x * invLen);
    forward.y = (float)(forward.y * invLen);
    forward.z = (float)(forward.z * invLen);

    double const leaderAlong = ((double)forward.y * leaderPos.y + (double)forward.z * leaderPos.z)
                               + (double)forward.x * leaderPos.x;
    double const selfAlong = ((double)snapshot.translation.x * forward.x
                              + (double)forward.z * snapshot.translation.z)
                             + (double)forward.y * snapshot.translation.y;

    return leaderAlong - selfAlong < LANE_LEADER_EXIT_DISTANCE;
}

void CLaneAction::ApplyEntryAlignmentBlend()
{
    Quaternion const laneQuat = MatrixToQuaternion(m_LanePose.rotation);

    float const blend = (float)((double)m_SecondsInLane * (1.0 / LANE_ALIGNMENT_SECONDS));

    Quaternion const blended = BlendQuaternions(m_EntryOrient, laneQuat, blend);

    m_LanePose.rotation = QuaternionToMatrix(blended);

    double const keep = 1.0 - blend;
    double const laneX = (double)blend * m_LanePose.translation.x;
    double const laneY = (double)blend * m_LanePose.translation.y;
    float const laneZ = (float)((double)blend * m_LanePose.translation.z);
    float const keepY = (float)(keep * m_EntryPathPos.y);
    float const keepZ = (float)(keep * m_EntryPathPos.z);
    m_LanePose.translation.x = (float)(keep * m_EntryPathPos.x + laneX);
    m_LanePose.translation.y = (float)(keepY + laneY);
    m_LanePose.translation.z = keepZ + laneZ;
}

// Retail: 0x062c19d0
void CLaneAction::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;

    if (m_TradelaneObjWatcher.Target() == nullptr || TradelaneObj() == nullptr || m_LaneState == LANE_DONE)
    {
        Stop();
        return;
    }

    // Before the lane changes the heading.
    Transform const snapshot = TradelaneObj()->GetTransform();

    float const dt = eventSim->delta_time;
    m_SecondsInLane += dt;

    float progress = 0.0f;

    if (m_LaneState == LANE_LEAVING)
    {
        if (StepLeaving(dt))
            return;
    }
    else
    {
        ProjectOntoSegment(m_LegStartXform, m_LegEndXform, &progress, &m_LanePose);
    }

    // A disruption acts from half of the way to the damaged or destroyed ring.
    if (m_LegEndXform.RingID != NO_OBJECT_ID)
    {
        IObjRW const* const ring = WatchedObject(m_LegEndRing);
        float health = ring != nullptr ? 1.0f : 0.0f;
        if (ring != nullptr)
            ring->GetStatus(health);

        if (health != 1.0f && (double)progress >= LANE_DISRUPTION_PROGRESS)
        {
            if (TradelaneObj()->IsPlayer())
                TradelaneObj()->PlayShipVoice(SHIP_VOICE_TRADE_LANE_DISRUPTED);

            RequestExit();
            return;
        }
    }

    if (m_LaneState == LANE_SPIN_UP || m_LaneState == LANE_CRUISE || m_LaneState == LANE_LAST_LEG)
    {
        if (progress >= 1.0f)
            AdvanceRingLeg(progress);

        IObjRW* formationLeader = nullptr;
        ApplyFollowerLateralOffset(formationLeader);

        if (ShouldExitAfterLeader(snapshot, formationLeader))
        {
            m_LaneState = LANE_LEAVING;
            return;
        }
    }

    // The speed rises with time and falls with distance.
    if (m_LaneState == LANE_SPIN_UP)
    {
        double const ramped = (double)dt * s_LaneSpinUpRate + m_SpeedFraction;
        m_SpeedFraction = (float)ramped;
        if (ramped >= 1.0)
        {
            m_LaneState = LANE_CRUISE;
            m_SpeedFraction = 1.0f;
        }
    }
    else if (m_LaneState == LANE_CRUISE)
    {
        m_SpeedFraction = 1.0f;
    }
    else if (m_LaneState == LANE_LAST_LEG)
    {
        m_SpeedFraction = (float)(1.0 - s_LaneLastLegRampDrop * progress);
    }

    // Both positions move, so that the blend changes only the sideways offset.
    float const laneSpeed = s_LaneTopSpeed * m_SpeedFraction;
    double const advance = (double)laneSpeed * dt;
    float const dx = (float)(-m_LanePose.rotation.e[0][2] * advance);
    float const dy = (float)(-m_LanePose.rotation.e[1][2] * advance);
    double const dz = -m_LanePose.rotation.e[2][2] * advance;

    m_LanePose.translation.x = dx + m_LanePose.translation.x;
    m_LanePose.translation.y = dy + m_LanePose.translation.y;
    m_LanePose.translation.z = (float)(dz + m_LanePose.translation.z);
    m_EntryPathPos.x = dx + m_EntryPathPos.x;
    m_EntryPathPos.y = dy + m_EntryPathPos.y;
    m_EntryPathPos.z = (float)(dz + m_EntryPathPos.z);

    // Full speed ends the alignment, too.
    if (m_LaneState == LANE_SPIN_UP && m_SecondsInLane < LANE_ALIGNMENT_SECONDS)
        ApplyEntryAlignmentBlend();

    CObject* const committed = const_cast<CObject*>(TradelaneObj()->Cobject());
    if (committed != nullptr && IsObjectClass(committed, CObject::CLASS_SHIP))
        static_cast<CShip*>(committed)->SetTradelaneSpeed(laneSpeed);

    // Only the position moves. The body can have a low speed during the whole ride.
    const_cast<CObject*>(TradelaneObj()->Cobject())->BeamObject(m_LanePose.translation, m_LanePose.rotation, true);
}
