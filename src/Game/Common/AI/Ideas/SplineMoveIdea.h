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

    bool SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context) override;

    // IDEA_RESULT_DONE at the end of the spline.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x16; }

    // In radians.
    float GetFaceAngle() const { return m_Face.GetRemainingAngle(); }

    void ClearWatchers()
    {
        m_Face.ClearWatcher();
        m_Move.ClearWatcher();
    }

    void Commit() override;

    // From 0 to 1.
    void SetBankBlendCap(float value);

    // value is a speed in m/s.
    void SetThrottleScale(float value);

    // Fly with the cruise engine.
    void SetWideMode(unsigned char value);

    // A MoveStopStyle, for the end of the spline.
    void SetStopStyle(int value);

    // newSpline must exist while the ship follows it.
    void SetSpline(ICRSplineSegment* newSpline);

private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    ICRSplineSegment* m_Spline;
    bool m_WideMode;       // with the cruise engine
    // The largest throttle.
    float m_BankBlendCap;
    // A MoveStopStyle, for the end of the spline.
    int m_StopStyle;
    // In m/s.
    float m_MaxSpeed;
    // In metres.
    float m_CoastDistance;
    // In metres.
    float m_SplineLength;
    // In metres. The step of the search on the spline.
    float m_StepNumerator;
    // In metres.
    float m_ExtrapolateBase;
    // The place of the ship on the spline, from 0 at P1 to 1 at P2.
    float m_PersistedT;
};
