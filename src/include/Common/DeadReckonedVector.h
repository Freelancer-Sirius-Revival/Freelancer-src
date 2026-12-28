// CDeadReckonedVector: a smooth position for a remote object, from samples with time stamps.
//
// Retail: Common.dll, class CDeadReckonedVector.

#pragma once

#include "Exports.h"
#include "Csys.h"

#include <cmath>
#include <cstddef>

constexpr float DEAD_RECKONED_MIN_LENGTH = 1e-05f;

// A quadratic curve goes through the last three samples. After a new sample a second curve leads
// from the projected position to the first one, so that the object does not jump.
//
// The inline members are compiled into each module. The others are only in Common.dll.
class SHARED_INLINE_API CDeadReckonedVector
{
public:
    CDeadReckonedVector();
    virtual ~CDeadReckonedVector();

    void AddSample(Vector const& pos, double timestamp);

    // The distance to the tracked position.
    double CalcError(Vector const& pos) const
    {
        double const dx = (double)pos.x - m_TrackedPosition.x;
        double const dy = (double)pos.y - m_TrackedPosition.y;
        double const dz = (double)pos.z - m_TrackedPosition.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }

    double ConvergeTime();
    // Moves on by dt seconds.
    void Doit(double dt);
    Vector const& GetProjectedPosition() const;

    // 0 is the newest sample, 2 the oldest.
    Vector const& GetSample(int index) const
    {
        return m_Samples[index];
    }

    // A vector that is too short stays as it is.
    void NormalizeProjectedPosition()
    {
        double const x = m_ProjectedPosition.x;
        double const y = m_ProjectedPosition.y;
        double const z = m_ProjectedPosition.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (len <= DEAD_RECKONED_MIN_LENGTH)
            return;

        double const invLen = 1.0 / len;
        m_ProjectedPosition.x = (float)(invLen * x);
        m_ProjectedPosition.y = (float)(invLen * y);
        m_ProjectedPosition.z = (float)(invLen * z);
    }

    void NormalizeTrackedPosition()
    {
        double const x = m_TrackedPosition.x;
        double const y = m_TrackedPosition.y;
        double const z = m_TrackedPosition.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (len <= DEAD_RECKONED_MIN_LENGTH)
            return;

        double const invLen = 1.0 / len;
        m_TrackedPosition.x = (float)(invLen * x);
        m_TrackedPosition.y = (float)(invLen * y);
        m_TrackedPosition.z = (float)(invLen * z);
    }

    // Adds half the acceleration times dt squared, not the acceleration times dt.
    Vector ProjectVelocity(double dt);
    void Reset();
    void SetMaxCorrectiveConvergeTime(double time);

public:
    const Vector& GetTrackedPosition() const { return m_TrackedPosition; }
    const Vector& GetVelocity() const { return m_Velocity; }
    const Vector& GetAcceleration() const { return m_Acceleration; }

private:
    void PushSample(Vector const& pos, double timestamp);
    // Sets the second curve. previousTime is the time in seconds between m_Samples[1] and the
    // projected position.
    void StartBlendCurve(double previousTime, bool straight);

private:
    Vector m_Samples[3];            // the newest first
    double m_Timestamps[3];         // in seconds
    // The start of the first curve.
    Vector m_BasePosition;
    // The start of the second curve.
    Vector m_BlendBasePosition;
    Vector m_ProjectedPosition;
    Vector m_TrackedPosition;       // on the first curve
    Vector m_Velocity;
    Vector m_BlendVelocity;
    Vector m_ConvergedVelocity;
    Vector m_Acceleration;
    Vector m_BlendAcceleration;
    int m_SampleCount;
    // In seconds. How long the second curve is used.
    double m_ConvergeWindow;
    double m_ElapsedTime;           // since the last sample
    // In seconds. The limit of m_ConvergeWindow for a straight correction.
    double m_MaxCorrectiveTime;
};
