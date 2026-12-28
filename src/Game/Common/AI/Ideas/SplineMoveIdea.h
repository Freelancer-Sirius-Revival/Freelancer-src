// A ship flies along a spline.
//
// Retail: Common.dll, class SplineMoveIdea.

#pragma once

#include "Idea.h"
#include "Common/ICRSplineSegment.h"
#include "MoveIdea.h"
#include "FaceIdea.h"

#include <cstddef>

class CSplineMoveIdea : public CBaseIdea  // retail: SplineMoveIdea
{
public:
    CSplineMoveIdea();

    bool SetContext(IObjRW* object, SystemManager* sys, IBehaviorManager* manager) override;

    // IDEA_RESULT_DONE at the end of the spline.
    IdeaResult Update(float deltaTime) override;

    // In radians.
    float GetFaceAngle() const { return m_Face.GetRemainingAngle(); }

    void ClearWatchers()
    {
        m_Face.ClearWatcher();
        m_Move.ClearWatcher();
    }

    void Commit() override;

    // From 0 to 1.
    void SetMaxThrottle(float value);

    // In m/s. Replaces the largest throttle.
    void SetMaxSpeed(float speed);

    // Fly with the cruise engine.
    void SetCruise(bool on);

    // For the end of the spline.
    void SetStopStyle(MoveStopStyle value);

    // newSpline must exist while the ship follows it.
    void SetSpline(ICRSplineSegment* newSpline);

private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    ICRSplineSegment* m_Spline;
    bool m_Cruise;                  // with the cruise engine
    float m_MaxThrottle;
    MoveStopStyle m_StopStyle;      // for the end of the spline
    // In m/s.
    float m_MaxSpeed;
    // In metres.
    float m_CoastDistance;
    // In metres.
    float m_SplineLength;
    // In metres. The step of the search for the place of the ship on the spline.
    float m_SearchStep;
    // In metres, around P2.
    float m_ArrivalRange;
    // The place of the ship on the spline, from 0 at P1 to 1 at P2.
    float m_ShipT;
};
