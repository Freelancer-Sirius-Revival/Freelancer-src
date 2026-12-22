// The Catmull-Rom orientation evaluator of the Thorn motion paths, with the quaternion logarithm
// and the squad control points behind it.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp.

#include "ThornInternal.h"
#include "ThornMath.h"
#include "X86Math/X86Math.h"

// Helpers local to this file.
namespace
{
    // Dst can be a or b.
    // Retail: 0x06f249c0
    void CoreQuatMul(Quaternion& dst, const Quaternion& a, const Quaternion& b)
    {
        dst = MultiplyQuaternions(a, b);
    }

    // 1 / |q|^2.
    void QuatInverseScale(const Quaternion& q, float& scale)
    {
        const float one = 1.0f;
        scale = one / (q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    }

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

    void QuatScale(Quaternion& dst, const Quaternion& q, float s)
    {
        dst.w = s * q.w;
        dst.x = s * q.x;
        dst.y = s * q.y;
        dst.z = s * q.z;
    }

    // Retail: 0x06f24070
    void QuatConjugate(Quaternion& dst, const Quaternion& q)
    {
        dst.w = q.w;
        dst.x = -q.x;
        dst.y = -q.y;
        dst.z = -q.z;
    }

    void QuatLogDiff(Quaternion& dst, const Quaternion& invCenter, const Quaternion& neighbor)
    {
        Quaternion product;
        CoreQuatMul(product, invCenter, neighbor);
        ThornMath::QuatLog(dst, product);
    }

    // The inner control point: q * exp(-1/4 (log(q^-1 q_prev) + log(q^-1 q_next))).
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
    // Retail: 0x06f248c0
    void QuatSquad(Quaternion& dst, const Quaternion& q1, const Quaternion& a, const Quaternion& b,
                   const Quaternion& q2, const float* t)
    {
        Quaternion const slerpAb = BlendQuaternions(a, b, *t);
        Quaternion const slerpQ = BlendQuaternions(q1, q2, *t);
        const float blend = SquadBlend(t);
        dst = BlendQuaternions(slerpQ, slerpAb, blend);
    }
} // namespace

// Retail: 0x06f21770
void EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                        const Quaternion& q3, float u, Quaternion& out)
{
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
}
