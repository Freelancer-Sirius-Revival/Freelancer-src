// Trade lane movement between successive pairs of rings.
// Retail: Common.dll, class LaneAction.

#pragma once

#include "Common/ActionDB.h"

// World position and travel orientation at one lane hardpoint.
struct LaneRingTransform
{
    IObjInspect const* Ring;
    Matrix Orient;
    Vector Pos;
};

// ActionDB owns the ride. Physics drives the ship until Stop releases control,
// then the next ActionDB update removes the action.
class CLaneAction : public PhySys::CController, public IAction  // retail: LaneAction
{
public:
    CLaneAction(IObjInspect const* entranceRing, IObjInspect const* secondRing, IObjRW* traveller,
                bool midLane);
    virtual ~CLaneAction();

    virtual char const* GetID() const override { return "LaneAction"; }

    virtual bool Update(float dt) override;
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    IObjInspect const* GetEntranceRing() const { return m_EntranceRing; }
    LaneRingTransform const& GetLegStartXform() const { return m_LegStartXform; }

    // Explicit exits and disruptions turn the ship away from the lane as it slows.
    void RequestExit();
    // CShip::StopTradelane passes true to avoid calling back into itself.
    void Stop(bool skipStopTradelane = false);

private:
    IObjRW* TradelaneObj() const;
    void InitializeApproach(bool midLane);
    void BuildRingTransform(IObjInspect const* ring, LaneRingTransform& outXform);
    void ProjectOntoSegment(LaneRingTransform const& a, LaneRingTransform const& b,
                            float* outProgress, Transform* outResult);
    bool StepLeaving(float dt);
    void AdvanceRingLeg(float& progress);
    void ApplyFollowerLateralOffset(IObjRW*& outFormationLeader);
    bool ShouldExitAfterLeader(Transform const& snapshot, IObjRW* formationLeader) const;
    void ApplyEntryAlignmentBlend();

    BaseWatcher m_TradelaneObjWatcher;
    IObjInspect const* m_EntranceRing;  // stays fixed for the stop notification
    LaneRingTransform m_LegStartXform;
    LaneRingTransform m_LegEndXform;   // Ring becomes null after the final crossing

    enum
    {
        LANE_STOPPED = 0,
        LANE_SPIN_UP = 1,   // accelerate from the ship's approach speed
        LANE_CRUISE = 2,
        LANE_LAST_LEG = 3,  // brake by distance to the final ring
        LANE_LEAVING = 4,   // brake by time along the ship's own heading
        LANE_DONE = 5,
    };
    unsigned int m_LaneState;
    bool m_TurnOnExit;
    bool m_Forward;  // next_ring and HpRightLane, otherwise prev_ring and HpLeftLane

    Transform m_LanePose;
    // The entry position advances with the ship so alignment removes the lateral
    // offset without pulling the ship back towards the entrance.
    Vector m_EntryPathPos;
    Quaternion m_EntryOrient;
    float m_SecondsInLane;

    // Fractions of the configured travel speed.
    float m_SpeedFraction;
    float m_ExitTargetFraction;  // approach speed for docking, 80 m/s for instant entry
    float m_ExitStartFraction;   // captured once when braking off the lane starts
};
