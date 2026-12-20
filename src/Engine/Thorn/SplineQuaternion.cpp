// The quaternion helpers of the Thorn spline paths: the quaternion log, exp and squad control
// points behind EvalCrOrientation (the Catmull-Rom orientation evaluator). CSplinePath
// (SplinePath.cpp) calls it; the quaternion core it uses (CoreQuatSlerp, CoreQuatSlerpWithMath)
// is there.
// Declared in ThornInternal.h.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp.

#include "ThornInternal.h"
#include "ThornMath.h"

// Helpers local to this file.
namespace
{
    // The math engine writes a separate result, so dst may alias a or b.
    // Retail: 0x06f249c0
    void CoreQuatMul(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        CI3DMathEngine* math = AcquireThornMathEngine();
        Quaternion inputA;
        Quaternion inputB;
        Quaternion product;
        // The math engine is acquired before the operands are read. MulQuat writes a separate
        // scratch result.
        inputA = a;
        inputB = b;
        math->MulQuat(product, inputA, inputB);
        dst = product;
    }

    // The inverse scale of EvalCrOrientation: unrounded ((X^2+Y^2)+Z^2)+W^2, reciprocal, one
    // float store.
    void QuatInverseScale(const Quaternion& q, float& scale)
    {
        const float one = 1.0f;
        scale = one / (q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    }

    // 2t(1-t) with the product unrounded before the doubling.
    float SquadBlend(const float* t)
    {
        const float one = 1.0f;
        const float blend = (one - *t) * *t * 2.0f;
        return blend;
    }

    void QuatAdd(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        dst.w = a.w + b.w;
        dst.x = a.x + b.x;
        dst.y = a.y + b.y;
        dst.z = a.z + b.z;
    }

    // Called with dst == q (EvalCrOrientation); each component reads only its own input.
    void QuatScale(Quaternion& dst, const Quaternion& q, float s)
    {
        dst.w = s * q.w;
        dst.x = s * q.x;
        dst.y = s * q.y;
        dst.z = s * q.z;
    }

    // Conjugation: W copied, XYZ negated.
    // Retail: 0x06f24070
    void QuatConjugate(Quaternion& dst, const Quaternion& q)
    {
        dst.w = q.w;
        dst.x = -q.x;
        dst.y = -q.y;
        dst.z = -q.z;
    }

    // log(q^-1 * neighbor), with q^-1 given.
    void QuatLogDiff(Quaternion& dst, const Quaternion& invCenter, const Quaternion& neighbor)
    {
        Quaternion product;
        CoreQuatMul(product, invCenter, neighbor);
        ThornMath::QuatLog(dst, product);
    }

    // Inner squad control: q * exp(-1/4 (log(q^{-1} q_prev) + log(q^{-1} q_next))).
    void QuatSquadControl(Quaternion& dst, const Quaternion& prev, const Quaternion& center,
                          const Quaternion& next, const Quaternion& invCenter)
    {
        Quaternion logPrev;
        Quaternion logNext;
        QuatLogDiff(logPrev, invCenter, prev);
        QuatLogDiff(logNext, invCenter, next);

        Quaternion sum;
        QuatAdd(sum, logPrev, logNext);
        Quaternion scaled;
        QuatScale(scaled, sum, -0.25f);

        Quaternion expQ;
        ThornMath::QuatExp(expQ, scaled);
        CoreQuatMul(dst, center, expQ);
    }

    // squad(q1,a,b,q2,t) = slerp(slerp(q1,q2,t), slerp(a,b,t), 2t(1-t))
    // None of the three slerp results is tested; the output is always stored.
    // Retail: 0x06f248c0
    void QuatSquad(Quaternion& dst, const Quaternion& q1, const Quaternion& a, const Quaternion& b,
                   const Quaternion& q2, const float* t)
    {
        Quaternion slerpAb;
        Quaternion slerpQ;
        CoreQuatSlerp(slerpAb, a, b, t);
        CoreQuatSlerp(slerpQ, q1, q2, t);
        // The math engine is acquired BEFORE T is read for Blend.
        CI3DMathEngine* math = AcquireThornMathEngine();
        const float blend = SquadBlend(t);
        CoreQuatSlerpWithMath(math, dst, slerpQ, slerpAb, &blend);
    }
} // namespace

// Interpolate from q1 to q2 using q0 and q3 to set the two squad controls.
// Retail: 0x06f21770
bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                       const Quaternion& q3, float u, Quaternion& out)
{
    // Both center inverses precede the first callback-capable math call.
    float scaleA;
    QuatInverseScale(q1, scaleA);
    Quaternion inverseA;
    QuatConjugate(inverseA, q1);
    QuatScale(inverseA, inverseA, scaleA);
    float scaleB;
    QuatInverseScale(q2, scaleB);
    Quaternion inverseB;
    QuatConjugate(inverseB, q2);
    QuatScale(inverseB, inverseB, scaleB);
    Quaternion controlA;
    Quaternion controlB;
    QuatSquadControl(controlA, q0, q1, q2, inverseA);
    QuatSquadControl(controlB, q1, q2, q3, inverseB);
    QuatSquad(out, q1, controlA, controlB, q2, &u);
    return true;
}
