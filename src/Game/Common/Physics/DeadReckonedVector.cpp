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

// Constants local to this file.
namespace
{
    // The cosine of 175 degrees. Below this the path is almost straight.
    constexpr double NEAR_STRAIGHT_DOT = -0.996194;
} // namespace

// Helpers local to this file.
namespace
{
    inline double LengthXZY(Vector const& v)
    {
        double const x = v.x;
        double const y = v.y;
        double const z = v.z;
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

void CDeadReckonedVector::PushSample(Vector const& pos, double timestamp)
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
    Vector const oldProjected = m_ProjectedPosition;
    m_BlendBasePosition = m_ProjectedPosition;
    double const window = m_ConvergeWindow;
    Vector const p1 = m_Samples[1];

    // The point on the first curve after window seconds.
    Vector const halfAcc = m_Acceleration * 0.5f;
    Vector const halfAccW = ScaleByDouble(halfAcc, window);
    Vector const accTerm = ScaleByDouble(halfAccW, window);
    Vector const velTerm = ScaleByDouble(m_Velocity, window);
    Vector const anchored = velTerm + m_BasePosition;
    Vector const target = accTerm + anchored;

    if (straight)
    {
        Vector const offset = target - oldProjected;
        m_BlendVelocity = ScaleByDouble(offset, 1.0 / window);
        m_BlendAcceleration = {0.0f, 0.0f, 0.0f};
        return;
    }

    // The curve goes through m_Samples[1] and reaches target after window seconds.
    double const k1 = 1.0 / previousTime - 1.0 / window;
    double const spanWindow = previousTime + window;
    double const k2 = previousTime / (spanWindow * window);
    double const k3 = window / (previousTime * spanWindow);
    Vector const p1K3 = ScaleByDouble(p1, k3);
    Vector const oldK1 = ScaleByDouble(oldProjected, k1);
    Vector const targetK2 = ScaleByDouble(target, k2);
    Vector const mixed = oldK1 - p1K3;
    m_BlendVelocity = targetK2 + mixed;

    // The rounding differs per component.
    double const l3 = 2.0 / (previousTime * (previousTime + window));
    float const p1XL3 = (float)(p1.x * l3);
    float const p1YL3 = (float)(p1.y * l3);
    double const p1ZL3 = p1.z * l3;
    double const l1 = 2.0 / (previousTime * window);
    double const oldxL1 = oldProjected.x * l1;
    float const oldyL1 = (float)(oldProjected.y * l1);
    float const oldzL1 = (float)(oldProjected.z * l1);
    double const l2 = 2.0 / (spanWindow * window);
    float const targetxL2 = (float)(target.x * l2);
    float const targetyL2 = (float)(target.y * l2);
    float const targetzL2 = (float)(target.z * l2);
    float const diffX = (float)(p1XL3 - oldxL1);
    float const diffY = p1YL3 - oldyL1;
    double const diffZ = p1ZL3 - oldzL1;
    m_BlendAcceleration.x = diffX + targetxL2;
    m_BlendAcceleration.y = diffY + targetyL2;
    m_BlendAcceleration.z = (float)(diffZ + targetzL2);
}

// The correction starts at the last projected position.
// Retail: 0x06290af0
void CDeadReckonedVector::AddSample(Vector const& pos, double timestamp)
{
    PushSample(pos, timestamp);

    double const dt01 = timestamp - m_Timestamps[1];
    ++m_SampleCount;
    bool nearStraight = false;
    double const dt12 = m_Timestamps[1] - m_Timestamps[2];
    m_BasePosition = m_Samples[0];
    double const span = dt12 + dt01;
    double prevElapsed = m_ElapsedTime - dt01;
    if (prevElapsed < 0.0)
    {
        prevElapsed = 0.0;
    }
    double const spanT = prevElapsed + dt01;
    m_ConvergeWindow = dt01;

    Vector const p0 = m_Samples[0];
    Vector const p1 = m_Samples[1];
    Vector const p2 = m_Samples[2];

    Vector newestToMiddle = p1 - p0;
    Vector oldestToMiddle = p1 - p2;
    double const newestLength = LengthXZY(newestToMiddle);
    double const oldestLength = LengthXZY(oldestToMiddle);

    bool quadraticFit = false;
    if (dt01 == 0.0 || dt12 == 0.0 || newestLength == 0.0 || oldestLength == 0.0)
    {
        // Without a curve the correction is a straight line.
        nearStraight = true;
    }
    else
    {
        double const invNewestLength = 1.0 / newestLength;
        newestToMiddle.x = (float)(newestToMiddle.x * invNewestLength);
        newestToMiddle.y = (float)(newestToMiddle.y * invNewestLength);
        newestToMiddle.z = (float)(newestToMiddle.z * invNewestLength);
        double const invOldestLength = 1.0 / oldestLength;
        oldestToMiddle.x = (float)(oldestToMiddle.x * invOldestLength);
        oldestToMiddle.y = (float)(oldestToMiddle.y * invOldestLength);
        oldestToMiddle.z = (float)(oldestToMiddle.z * invOldestLength);

        double const dot = ((double)oldestToMiddle.x * newestToMiddle.x + (double)oldestToMiddle.z * newestToMiddle.z) +
                           (double)oldestToMiddle.y * newestToMiddle.y;

        // A sharp turn (dot above 0) gets no curve.
        if (dot <= 0.0)
        {
            if (dot < NEAR_STRAIGHT_DOT)
            {
                nearStraight = true;
            }

            double const invSpanDt12 = 1.0 / (span * dt12);
            double const coefP2 = invSpanDt12 * dt01;
            Vector const p2Term = ScaleByDouble(p2, coefP2);
            double const invDt01 = 1.0 / dt01;
            double const coefP1 = 1.0 / dt12 + invDt01;
            Vector const p1Term = ScaleByDouble(p1, coefP1);
            double const coefP0 = 1.0 / span + invDt01;
            Vector const p0Term = ScaleByDouble(p0, coefP0);
            Vector const outer = p2Term - p1Term;
            m_Velocity = p0Term + outer;

            Vector const p2Acc = ScaleByDouble(p2, invSpanDt12 + invSpanDt12);
            Vector const p1Acc = ScaleByDouble(p1, 2.0 / (dt12 * dt01));
            Vector const p0Acc = ScaleByDouble(p0, 2.0 / (span * dt01));
            Vector const outerAcc = p2Acc - p1Acc;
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
            Vector const secant = p0 - p1;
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
    double const elapsed = dt + m_ElapsedTime;
    m_ElapsedTime = elapsed;

    if (m_SampleCount == 0)
    {
        float const t = (float)elapsed;
        Vector const drift = m_ConvergedVelocity * t;
        m_ProjectedPosition = m_Samples[0] + drift;
        return;
    }

    double const elapsed2 = elapsed * elapsed;
    bool const blending = elapsed < m_ConvergeWindow;
    float const elapsed2f = (float)elapsed2;

    {
        Vector const halfAcc = m_Acceleration * 0.5f;
        Vector const accTerm = ScaleByDouble(halfAcc, elapsed2);
        Vector const velTerm = ScaleByDouble(m_Velocity, elapsed);
        Vector const anchored = m_BasePosition + velTerm;
        m_TrackedPosition = accTerm + anchored;
    }

    if (!blending)
    {
        m_ProjectedPosition = m_TrackedPosition;
        Vector const halfAcc = m_Acceleration * 0.5f;
        Vector const accTerm = halfAcc * elapsed2f;
        m_ConvergedVelocity = accTerm + m_Velocity;
        return;
    }

    Vector const halfAcc2 = m_BlendAcceleration * 0.5f;
    Vector const accTerm2 = halfAcc2 * elapsed2f;
    Vector const velTerm2 = ScaleByDouble(m_BlendVelocity, m_ElapsedTime);
    Vector const anchored2 = velTerm2 + m_BlendBasePosition;
    m_ProjectedPosition = accTerm2 + anchored2;
    m_ConvergedVelocity = accTerm2 + m_BlendVelocity;
}

// Retail: 0x062917b0
Vector const& CDeadReckonedVector::GetProjectedPosition() const
{
    return m_ProjectedPosition;
}

// Adds half the acceleration times dt squared, not the acceleration times dt.
// Retail: 0x062916e0
Vector CDeadReckonedVector::ProjectVelocity(double dt)
{
    float const hx = m_Acceleration.x * 0.5f;
    float const hy = m_Acceleration.y * 0.5f;
    float const hz = m_Acceleration.z * 0.5f;
    float const ax = (float)(hx * dt);
    float const ay = (float)(hy * dt);
    float const px = (float)(ax * dt);
    float const py = (float)(ay * dt);
    double const pz = (dt * hz) * dt;
    return {px + m_Velocity.x, py + m_Velocity.y, (float)(pz + m_Velocity.z)};
}

// Retail: 0x06291790
void CDeadReckonedVector::SetMaxCorrectiveConvergeTime(double time)
{
    m_MaxCorrectiveTime = time;
}
