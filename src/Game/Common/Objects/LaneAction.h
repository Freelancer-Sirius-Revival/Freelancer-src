// The way of a ship through a trade lane, ring by ring. Retail: Common.dll, class LaneAction.

#pragma once

#include "Common/ActionDB.h"

// A lane hardpoint of a ring, in world space.
struct LaneRingTransform
{
    WorldObjectID RingID;
    Matrix Orient;
    Vector Pos;
};

// ActionDB owns the action. Physics moves the ship until Stop; the next ActionDB update then
// deletes the action.
class CLaneAction : public PhySys::CController, public IAction  // retail: LaneAction
{
public:
    CLaneAction(const IObjInspect* entranceRing, const IObjInspect* secondRing, const IObjRW* traveller,
                bool midLane);
    virtual ~CLaneAction();

    virtual const char* GetID() const override { return "LaneAction"; }

    virtual bool Update(float dt) override;
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    WorldObjectID GetEntranceRingID() const { return m_EntranceRingID; }
    WorldObjectID GetLegStartRingID() const { return m_LegStartXform.RingID; }

    // The ship turns away from the lane and slows down.
    void RequestExit();
    // skipStopTradelane: the caller is CShip::StopTradelane.
    void Stop(bool skipStopTradelane = false);

private:
    IObjRW* TradelaneObj() const;
    void InitializeApproach(bool midLane);
    void BuildRingTransform(const IObjInspect* ring, LaneRingTransform& outXform);
    void SetLegEnd(const IObjInspect* ring);
    void ProjectOntoSegment(const LaneRingTransform& a, const LaneRingTransform& b,
                            float* outProgress, Transform* outResult);
    bool StepLeaving(float dt);
    void AdvanceRingLeg(float& progress);
    void ApplyFollowerLateralOffset(IObjRW*& outFormationLeader);
    bool ShouldExitAfterLeader(const Transform& snapshot, const IObjRW* formationLeader) const;
    void ApplyEntryAlignmentBlend();

    BaseWatcher m_TradelaneObjWatcher;
    WorldObjectID m_EntranceRingID;    // stays fixed for the stop notification
    LaneRingTransform m_LegStartXform;
    LaneRingTransform m_LegEndXform;   // RingID becomes 0 after the final crossing
    BaseWatcher m_LegEndRing;

    enum LaneState
    {
        LANE_STOPPED = 0,
        LANE_SPIN_UP = 1,   // accelerate from the ship's approach speed
        LANE_CRUISE = 2,
        LANE_LAST_LEG = 3,  // brake by distance to the final ring
        LANE_LEAVING = 4,   // brake by time along the ship's own heading
        LANE_DONE = 5,
    };
    LaneState m_LaneState;
    bool m_TurnOnExit;
    bool m_Forward;  // next_ring and HpRightLane, otherwise prev_ring and HpLeftLane

    Transform m_LanePose;
    // Moves along with the ship, so that the alignment removes only the sideways offset.
    Vector m_EntryPathPos;
    Quaternion m_EntryOrient;
    float m_SecondsInLane;

    // Fractions of the configured travel speed.
    float m_SpeedFraction;
    float m_ExitTargetFraction;  // approach speed for docking, 80 m/s for instant entry
    float m_ExitStartFraction;   // captured once when braking off the lane starts
};
