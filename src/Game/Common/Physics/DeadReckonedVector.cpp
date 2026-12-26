// CDeadReckonedVector: a smooth position for a remote object, from samples with time stamps.
//
// The inline members are in Common/DeadReckonedVector.h.
//
// Retail: Common.dll, class CDeadReckonedVector.

#include "Common/DeadReckonedVector.h"
#include "Math/VectorX87.h"

#include <cmath>

// A curve goes through the three newest samples, with time 0 at the newest. After each sample a
// second curve leads from the last projected position to the first curve within m_ConvergeWindow
// seconds. Doit follows the second curve first, then the first.
//
// Vectors are rounded to float after each step, all other values are double.

namespace
{
    // The cosine of 175 degrees. Below this the path is almost straight.
    constexpr double NEAR_STRAIGHT_DOT = -0.996194;
} // namespace

namespace
{
    inline double LengthXZY(const Vector& v)
    {
        const double x = v.x;
        const double y = v.y;
        const double z = v.z;
        return sqrt((x * x + z * z) + y * y);
    }
} // namespace

// GetSample and Doit can read the samples before the first one arrives.
// Retail: 0x06290930
CDeadReckonedVector::CDeadReckonedVector()
{
    for (int index = 0; index < 3; ++index)
    {
        m_Samples[index] = {0.0f, 0.0f, 0.0f};
        m_Timestamps[index] = 0.0;
    }
    Reset();
}

// Retail: 0x06290a10
CDeadReckonedVector::~CDeadReckonedVector()
{
}

// The samples stay, because Doit can still use them.
// Retail: 0x06290a20
void CDeadReckonedVector::Reset()
{
    m_BasePosition = {0.0f, 0.0f, 0.0f};
    m_BlendBasePosition = {0.0f, 0.0f, 0.0f};
    m_ProjectedPosition = {0.0f, 0.0f, 0.0f};
    m_TrackedPosition = {0.0f, 0.0f, 0.0f};
    m_Velocity = {0.0f, 0.0f, 0.0f};
    m_BlendVelocity = {0.0f, 0.0f, 0.0f};
    m_ConvergedVelocity = {0.0f, 0.0f, 0.0f};
    m_Acceleration = {0.0f, 0.0f, 0.0f};
    m_BlendAcceleration = {0.0f, 0.0f, 0.0f};
    m_SampleCount = 0;
    m_ConvergeWindow = 0.0;
    m_ElapsedTime = 0.0;
    m_MaxCorrectiveTime = 0.25;
}

void CDeadReckonedVector::PushSample(const Vector& pos, double timestamp)
{
    // The first sample fills all three places.
    if (m_SampleCount == 0)
    {
        m_Samples[0] = pos;
        m_Samples[1] = pos;
        m_Samples[2] = pos;
        m_Timestamps[0] = timestamp;
        m_Timestamps[1] = timestamp;
        m_Timestamps[2] = timestamp;
    }
    else
    {
        if (m_SampleCount == 1)
        {
            m_Samples[1] = m_Samples[0];
            m_Samples[0] = pos;
        }
        else
        {
            m_Samples[2] = m_Samples[1];
            m_Samples[1] = m_Samples[0];
            m_Samples[0] = pos;
            m_Timestamps[2] = m_Timestamps[1];
        }
        m_Timestamps[1] = m_Timestamps[0];
        m_Timestamps[0] = timestamp;
    }
}

void CDeadReckonedVector::StartBlendCurve(double previousTime, bool straight)
{
    const Vector oldProjected = m_ProjectedPosition;
    m_BlendBasePosition = m_ProjectedPosition;
    const double window = m_ConvergeWindow;
    const Vector p1 = m_Samples[1];

    // The point on the first curve after window seconds.
    const Vector halfAcc = m_Acceleration * 0.5f;
    const Vector halfAccW = ScaleByDouble(halfAcc, window);
    const Vector accTerm = ScaleByDouble(halfAccW, window);
    const Vector velTerm = ScaleByDouble(m_Velocity, window);
    const Vector anchored = velTerm + m_BasePosition;
    const Vector target = accTerm + anchored;

    if (straight)
    {
        const Vector offset = target - oldProjected;
        m_BlendVelocity = ScaleByDouble(offset, 1.0 / window);
        m_BlendAcceleration = {0.0f, 0.0f, 0.0f};
        return;
    }

    // The curve goes through m_Samples[1] and reaches target after window seconds.
    const double k1 = 1.0 / previousTime - 1.0 / window;
    const double spanWindow = previousTime + window;
    const double k2 = previousTime / (spanWindow * window);
    const double k3 = window / (previousTime * spanWindow);
    const Vector p1K3 = ScaleByDouble(p1, k3);
    const Vector oldK1 = ScaleByDouble(oldProjected, k1);
    const Vector targetK2 = ScaleByDouble(target, k2);
    const Vector mixed = oldK1 - p1K3;
    m_BlendVelocity = targetK2 + mixed;

    // The rounding differs per component.
    const double l3 = 2.0 / (previousTime * (previousTime + window));
    const float p1XL3 = (float)(p1.x * l3);
    const float p1YL3 = (float)(p1.y * l3);
    const double p1ZL3 = p1.z * l3;
    const double l1 = 2.0 / (previousTime * window);
    const double oldxL1 = oldProjected.x * l1;
    const float oldyL1 = (float)(oldProjected.y * l1);
    const float oldzL1 = (float)(oldProjected.z * l1);
    const double l2 = 2.0 / (spanWindow * window);
    const float targetxL2 = (float)(target.x * l2);
    const float targetyL2 = (float)(target.y * l2);
    const float targetzL2 = (float)(target.z * l2);
    const float diffX = (float)(p1XL3 - oldxL1);
    const float diffY = p1YL3 - oldyL1;
    const double diffZ = p1ZL3 - oldzL1;
    m_BlendAcceleration.x = diffX + targetxL2;
    m_BlendAcceleration.y = diffY + targetyL2;
    m_BlendAcceleration.z = (float)(diffZ + targetzL2);
}

// The correction starts at the last projected position.
// Retail: 0x06290af0
void CDeadReckonedVector::AddSample(const Vector& pos, double timestamp)
{
    PushSample(pos, timestamp);

    const double dt01 = timestamp - m_Timestamps[1];
    ++m_SampleCount;
    bool nearStraight = false;
    const double dt12 = m_Timestamps[1] - m_Timestamps[2];
    m_BasePosition = m_Samples[0];
    const double span = dt12 + dt01;
    double prevElapsed = m_ElapsedTime - dt01;
    if (prevElapsed < 0.0)
    {
        prevElapsed = 0.0;
    }
    const double spanT = prevElapsed + dt01;
    m_ConvergeWindow = dt01;

    const Vector p0 = m_Samples[0];
    const Vector p1 = m_Samples[1];
    const Vector p2 = m_Samples[2];

    Vector newestToMiddle = p1 - p0;
    Vector oldestToMiddle = p1 - p2;
    const double newestLength = LengthXZY(newestToMiddle);
    const double oldestLength = LengthXZY(oldestToMiddle);

    bool quadraticFit = false;
    if (dt01 == 0.0 || dt12 == 0.0 || newestLength == 0.0 || oldestLength == 0.0)
    {
        // Without a curve the correction is a straight line.
        nearStraight = true;
    }
    else
    {
        const double invNewestLength = 1.0 / newestLength;
        newestToMiddle.x = (float)(newestToMiddle.x * invNewestLength);
        newestToMiddle.y = (float)(newestToMiddle.y * invNewestLength);
        newestToMiddle.z = (float)(newestToMiddle.z * invNewestLength);
        const double invOldestLength = 1.0 / oldestLength;
        oldestToMiddle.x = (float)(oldestToMiddle.x * invOldestLength);
        oldestToMiddle.y = (float)(oldestToMiddle.y * invOldestLength);
        oldestToMiddle.z = (float)(oldestToMiddle.z * invOldestLength);

        const double dot = ((double)oldestToMiddle.x * newestToMiddle.x + (double)oldestToMiddle.z * newestToMiddle.z) +
                           (double)oldestToMiddle.y * newestToMiddle.y;

        // A sharp turn (dot above 0) gets no curve.
        if (dot <= 0.0)
        {
            if (dot < NEAR_STRAIGHT_DOT)
            {
                nearStraight = true;
            }

            const double invSpanDt12 = 1.0 / (span * dt12);
            const double coefP2 = invSpanDt12 * dt01;
            const Vector p2Term = ScaleByDouble(p2, coefP2);
            const double invDt01 = 1.0 / dt01;
            const double coefP1 = 1.0 / dt12 + invDt01;
            const Vector p1Term = ScaleByDouble(p1, coefP1);
            const double coefP0 = 1.0 / span + invDt01;
            const Vector p0Term = ScaleByDouble(p0, coefP0);
            const Vector outer = p2Term - p1Term;
            m_Velocity = p0Term + outer;

            const Vector p2Acc = ScaleByDouble(p2, invSpanDt12 + invSpanDt12);
            const Vector p1Acc = ScaleByDouble(p1, 2.0 / (dt12 * dt01));
            const Vector p0Acc = ScaleByDouble(p0, 2.0 / (span * dt01));
            const Vector outerAcc = p2Acc - p1Acc;
            m_Acceleration = p0Acc + outerAcc;

            quadraticFit = true;
        }
    }

    if (!quadraticFit)
    {
        if (dt01 == 0.0)
        {
            m_Velocity = {0.0f, 0.0f, 0.0f};
        }
        else
        {
            const Vector secant = p0 - p1;
            m_Velocity = ScaleByDouble(secant, 1.0 / dt01);
        }
        m_Acceleration = {0.0f, 0.0f, 0.0f};
        if (m_ConvergeWindow > m_MaxCorrectiveTime)
        {
            m_ConvergeWindow = m_MaxCorrectiveTime;
        }
    }

    if (m_ConvergeWindow > 0.0)
        StartBlendCurve(spanT, nearStraight);

    m_ElapsedTime = 0.0;
}

// Retail: 0x06291780
double CDeadReckonedVector::ConvergeTime()
{
    return m_ConvergeWindow;
}

// Retail: 0x062917c0
void CDeadReckonedVector::Doit(double dt)
{
    const double elapsed = dt + m_ElapsedTime;
    m_ElapsedTime = elapsed;

    if (m_SampleCount == 0)
    {
        const float t = (float)elapsed;
        const Vector drift = m_ConvergedVelocity * t;
        m_ProjectedPosition = m_Samples[0] + drift;
        return;
    }

    const double elapsed2 = elapsed * elapsed;
    const bool blending = elapsed < m_ConvergeWindow;
    const float elapsed2f = (float)elapsed2;

    {
        const Vector halfAcc = m_Acceleration * 0.5f;
        const Vector accTerm = ScaleByDouble(halfAcc, elapsed2);
        const Vector velTerm = ScaleByDouble(m_Velocity, elapsed);
        const Vector anchored = m_BasePosition + velTerm;
        m_TrackedPosition = accTerm + anchored;
    }

    if (!blending)
    {
        m_ProjectedPosition = m_TrackedPosition;
        const Vector halfAcc = m_Acceleration * 0.5f;
        const Vector accTerm = halfAcc * elapsed2f;
        m_ConvergedVelocity = accTerm + m_Velocity;
        return;
    }

    const Vector halfAcc2 = m_BlendAcceleration * 0.5f;
    const Vector accTerm2 = halfAcc2 * elapsed2f;
    const Vector velTerm2 = ScaleByDouble(m_BlendVelocity, m_ElapsedTime);
    const Vector anchored2 = velTerm2 + m_BlendBasePosition;
    m_ProjectedPosition = accTerm2 + anchored2;
    m_ConvergedVelocity = accTerm2 + m_BlendVelocity;
}

// Retail: 0x062917b0
const Vector& CDeadReckonedVector::GetProjectedPosition() const
{
    return m_ProjectedPosition;
}

// Adds half the acceleration times dt squared, not the acceleration times dt.
// Retail: 0x062916e0
Vector CDeadReckonedVector::ProjectVelocity(double dt)
{
    const float hx = m_Acceleration.x * 0.5f;
    const float hy = m_Acceleration.y * 0.5f;
    const float hz = m_Acceleration.z * 0.5f;
    const float ax = (float)(hx * dt);
    const float ay = (float)(hy * dt);
    const float px = (float)(ax * dt);
    const float py = (float)(ay * dt);
    const double pz = (dt * hz) * dt;
    return {px + m_Velocity.x, py + m_Velocity.y, (float)(pz + m_Velocity.z)};
}

// Retail: 0x06291790
void CDeadReckonedVector::SetMaxCorrectiveConvergeTime(double time)
{
    m_MaxCorrectiveTime = time;
}
