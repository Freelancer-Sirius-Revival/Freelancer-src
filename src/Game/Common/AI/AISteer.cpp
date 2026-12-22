// Turns a wanted direction into an orientation and a throttle per axis.
//
// See AISteerInternal.h. The rounding reaches the movement of the ships.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/SystemManager.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // A shorter direction becomes zero.
    constexpr float MIN_DIRECTION_LENGTH = 0.01f;
    // A shorter forward direction gives the reference. An up direction that is closer to the
    // forward direction is not used.
    constexpr double MIN_FORWARD_LENGTH_SQUARED = 0.0001;
    constexpr double UP_HINT_PARALLEL_COSINE = 0.999;
    constexpr float NEARLY_PARALLEL_COSINE = 0.9999f;
    constexpr double MIN_FRAME_DIRECTION_LENGTH_SQUARED = 1e-05;
    // In rad/s. A lower speed counts as 0.
    constexpr float MIN_TURN_ANGULAR_SPEED = 0.01f;
    constexpr double MIN_TURN_TIME_ANGULAR_SPEED = 0.001;
    // The throttle falls when the remaining angle is below this part of the angle that the ship
    // needs to stop.
    constexpr double TURN_REACH_SHARE = 0.98;
    constexpr float MIN_TURN_REACH = 0.001f;
    // How much the new throttle for pitch and yaw can exceed the old one.
    constexpr float AXIS_THROTTLE_MARGIN = 0.4f;
    constexpr double MIN_ROLL_COMMAND_LENGTH_SQUARED = 0.01;
    // The part of roll rises up to the ramp angle, then stays at the plateau up to 90 degrees and
    // is 1 above.
    constexpr float BANK_BLEND_RAMP_ANGLE = PI_FLOAT / 8.0f;
    constexpr float BANK_BLEND_RAMP_SCALE = 8.0f / PI_FLOAT;
    constexpr float BANK_BLEND_PLATEAU = 0.5f;
    // Closer to the forward direction the ship does not bank.
    constexpr float BANK_WORLD_ALIGNED_COSINE = 0.98f;
    // Closer to the target direction the ship does not turn.
    constexpr float STEER_ALIGNED_COSINE = 0.999f;
    // 45 degrees.
    constexpr float PERPENDICULAR_FRAME_MAX_COSINE = 0.707f;
    constexpr float MIN_ROLL_SCALE = 0.01f;
    constexpr float MIN_BANK_THROTTLE = 0.4f;
    // In radians.
    constexpr double ROLL_BLEND_ANGLE_PAD = (double)(PI_FLOAT / 10.0f);
    constexpr float MIN_ROLL_BLEND = 0.005f;
    constexpr float RELATIVE_DIR_MAX_COSINE = 0.999f;
    // For TurnHelper::GetAngularThrottle.
    constexpr float MIN_TURN_AXIS_LENGTH_SQUARED = 1e-5f;
    constexpr double MIN_TURN_AXIS_XY = 0.001;
    constexpr double TURN_AXIS_Z_SNAP = 0.1;
} // namespace

// Helpers local to this file.
namespace
{
    double BankDot(Vector const& a, Vector const& b);
    void BankNormalizeOrZero(Vector& v);

    float ClampedFloatDot(Vector const& a, Vector const& b)
    {
        float const d = (float)BankDot(a, b);
        if (d > 1.0f)
            return 1.0f;
        if (d < -1.0f)
            return -1.0f;
        return d;
    }
} // namespace

// reference gives the roll if upHint is null or too close to forward. A forward that is almost
// zero gives reference.
// Retail: 0x062e1f40
void BuildOrientationBasis(Matrix& out, Matrix const& reference, Vector const& forward, Vector const* upHint)
{
    Matrix result;

    Vector zRaw = -forward;

    double const zRawSq = ((double)zRaw.y * zRaw.y + (double)zRaw.z * zRaw.z) + (double)zRaw.x * zRaw.x;
    if (zRawSq < MIN_FORWARD_LENGTH_SQUARED)
    {
        out = reference;
        return;
    }

    Vector z = zRaw;
    BankNormalizeOrZero(z);

    if (upHint != nullptr)
    {
        double d = BankDot(*upHint, z);
        if (d > 1.0f)
            d = 1.0f;
        else if (d < -1.0f)
            d = -1.0f;
        if (std::fabs(d) < UP_HINT_PARALLEL_COSINE)
        {
            Vector right;
            VecCross3(&right, upHint, &z);
            BankNormalizeOrZero(right);
            Vector up;
            VecCross3(&up, &z, &right);

            result.e[0][0] = right.x; result.e[1][0] = right.y; result.e[2][0] = right.z;
            result.e[0][1] = up.x;    result.e[1][1] = up.y;    result.e[2][1] = up.z;
            result.e[0][2] = z.x;     result.e[1][2] = z.y;     result.e[2][2] = z.z;
            out = result;
            return;
        }
    }

    // The axes of reference replace the up direction.
    Vector right = MatrixColumn0(reference);
    Vector up = MatrixColumn1(reference);
    float const d0 = ClampedFloatDot(right, z);
    float const d1 = ClampedFloatDot(up, z);

    if (std::fabs((double)d1) < (double)NEARLY_PARALLEL_COSINE)
    {
        Vector zScaled;
        zScaled.x = d1 * z.x;
        zScaled.y = d1 * z.y;
        zScaled.z = d1 * z.z;
        up -= zScaled;
        BankNormalizeOrZero(up);
        Vector cross;
        VecCross3(&cross, &up, &z);
        VecNormalize3(&cross, &right);
        // Not upside down compared with reference.
        if (BankDot(right, MatrixColumn0(reference)) < 0.0)
        {
            right *= -1.0f;
            up *= -1.0f;
            VecCross3(&cross, &z, &right);
            VecNormalize3(&cross, &up);
        }
    }
    else
    {
        Vector zScaled;
        zScaled.x = d0 * z.x;
        zScaled.y = d0 * z.y;
        zScaled.z = d0 * z.z;
        right -= zScaled;
        Vector normalized;
        VecNormalize3(&right, &normalized);
        right = normalized;
        Vector cross;
        VecCross3(&cross, &z, &right);
        VecNormalize3(&cross, &up);
        if (BankDot(up, MatrixColumn1(reference)) < 0.0)
        {
            right *= -1.0f;
            up *= -1.0f;
        }
    }

    result.e[0][0] = right.x; result.e[1][0] = right.y; result.e[2][0] = right.z;
    result.e[0][1] = up.x;    result.e[1][1] = up.y;    result.e[2][1] = up.z;
    result.e[0][2] = z.x;     result.e[1][2] = z.y;     result.e[2][2] = z.z;
    out = result;
}

// False if direction is too short or too close to reference.
// Retail: 0x062e3460
bool BuildPerpendicularFrame(Vector const& direction, Matrix* outFrame, float dotThreshold, Vector const* reference)
{
    double const lenSqDir = ((double)direction.x * direction.x +
                             (double)direction.y * direction.y) +
                            (double)direction.z * direction.z;
    if (lenSqDir < MIN_FRAME_DIRECTION_LENGTH_SQUARED)
        return false;

    Vector negDir{ -direction.x, -direction.y, -direction.z };
    double const negDirLen = std::sqrt(((double)negDir.x * negDir.x +
                                        (double)negDir.y * negDir.y) +
                                       (double)negDir.z * negDir.z);
    if (negDirLen > (double)MIN_DIRECTION_LENGTH)
        negDir /= (float)negDirLen;
    else
        negDir = Vector{ 0.0f, 0.0f, 0.0f };

    Vector const column2 = negDir;
    Vector ref{ 0.0f, 1.0f, 0.0f };
    if (reference != nullptr)
        ref = *reference;
    if (outFrame == nullptr)
        return false;

    double dot = ((double)negDir.z * ref.z + (double)negDir.y * ref.y) + (double)ref.x * negDir.x;
    if (dot > 1.0)
        dot = 1.0;
    else if (dot < -1.0)
        dot = -1.0;
    if (!((double)dotThreshold > std::fabs(dot)))
        return false;

    Vector right;
    right.x = (float)((double)negDir.z * ref.y - (double)negDir.y * ref.z);
    right.y = (float)((double)ref.z * negDir.x - (double)negDir.z * ref.x);
    right.z = (float)((double)negDir.y * ref.x - (double)ref.y * negDir.x);
    double const rightLen = std::sqrt(((double)right.z * right.z +
                                       (double)right.y * right.y) +
                                      (double)right.x * right.x);
    if (rightLen > (double)MIN_DIRECTION_LENGTH)
        right /= (float)rightLen;
    else
        right = Vector{ 0.0f, 0.0f, 0.0f };

    Vector up;
    up.x = (float)((double)right.z * negDir.y - (double)right.y * negDir.z);
    up.y = (float)((double)negDir.z * right.x - (double)right.z * negDir.x);
    up.z = (float)((double)right.y * negDir.x - (double)negDir.y * right.x);

    outFrame->e[0][0] = right.x;
    outFrame->e[2][0] = right.z;
    outFrame->e[0][1] = up.x;
    outFrame->e[1][0] = right.y;
    outFrame->e[2][1] = up.z;
    outFrame->e[1][1] = up.y;
    MatrixSetColumn2(*outFrame, column2);
    return true;
}

// Turns reference by spreadAngle about a random axis, then rolls it by bankAngle. Without a
// bankAngle y is up. Both are in radians.
// Retail: 0x062e2630
Matrix* BuildRandomSpreadFrame(Matrix& out, Matrix const& reference,
                                          float spreadAngle, float bankAngle)
{
    Matrix working;
    Matrix frame;
    Matrix result;
    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 3; ++col)
        {
            working.e[row][col] = 0.0f;
            frame.e[row][col] = 0.0f;
            result.e[row][col] = 0.0f;
        }
    }

    Quaternion const quat0 = MatrixToQuaternion(reference);

    Vector const randomAxis = RandomVector(1.0f);
    double const halfAngle = (double)spreadAngle * 0.5f;
    Quaternion quat1;
    quat1.w = X87CosF(halfAngle);
    double const axisLen = std::sqrt(((double)randomAxis.y * randomAxis.y +
                                      (double)randomAxis.z * randomAxis.z) +
                                     (double)randomAxis.x * randomAxis.x);
    float const axisScale = (float)(X87Sin(halfAngle) / axisLen);
    quat1.x = randomAxis.x * axisScale;
    quat1.y = randomAxis.y * axisScale;
    quat1.z = randomAxis.z * axisScale;

    Quaternion const combined = MultiplyQuaternions(quat0, quat1);

    frame = QuaternionToMatrix(combined);

    working = frame;

    bool const useReferenceUp = bankAngle > 0.0f;

    Vector const forward{ -frame.e[0][2], -frame.e[1][2], -frame.e[2][2] };

    Vector upHint;
    if (useReferenceUp)
    {
        upHint = Vector{ reference.e[0][1], reference.e[1][1], reference.e[2][1] };
    }
    else
    {
        upHint = Vector{ 0.0f, 1.0f, 0.0f };
    }

    BuildOrientationBasis(result, working, forward, &upHint);
    working = result;

    if (useReferenceUp)
    {
        // Freelancer means to choose the side of the roll here, but the roll is always positive.
        // The number is drawn all the same, because it changes the ones that follow.
        double const rollAngle = bankAngle;
        (void)std::rand();

        float const cosRoll = X87CosF(rollAngle);
        double const sinRoll = X87Sin(rollAngle);
        for (int row = 0; row < 3; ++row)
        {
            double const col0 = working.e[row][0];
            double const col1 = working.e[row][1];
            working.e[row][0] = (float)(sinRoll * col1 + col0 * cosRoll);
            working.e[row][1] = (float)(cosRoll * col1 - col0 * sinRoll);
        }
    }

    out = working;
    return &out;
}

// Helpers local to this file.
namespace
{
    // The part of source along column.
    Vector LimitProjectOntoColumn(Vector const& source, Vector const& column)
    {
        Vector sourceDir;
        VecNormalize3(&source, &sourceDir);
        Vector columnDir;
        VecNormalize3(&column, &columnDir);
        float const cosine = (float)(ClampedDot3(sourceDir, columnDir));
        double const length = std::sqrt(((double)source.x * source.x +
                                         (double)source.y * source.y) +
                                        (double)source.z * source.z);
        float const scale = (float)(length * cosine);
        Vector projected;
        projected.x = columnDir.x * scale;
        projected.y = columnDir.y * scale;
        projected.z = columnDir.z * scale;
        return projected;
    }

    float LimitClampedAcos(Vector const& a, Vector const& b)
    {
        double const dot = ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
        float clamped = (float)dot;
        if (dot > 1.0)
            clamped = 1.0f;
        else if (clamped < -1.0f)
            clamped = -1.0f;
        return X87AcosF(clamped);
    }
} // namespace

// Limits pitch and yaw together, so that the ship does not turn past the target. Roll is limited on
// its own.
// Retail: 0x062e2c70
Vector* LimitAxisThrottleForTurn(Vector& out, IObjInspect const* obj, Vector command,
                                            Matrix const* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend)
{
    if (obj == nullptr)
    {
        out = command;
        return &out;
    }

    Matrix const frame = obj->GetTransform().rotation;

    Vector const col0 = MatrixColumn0(frame);
    Vector const col1 = MatrixColumn1(frame);
    Vector const col2 = MatrixColumn2(frame);

    Vector p0 = LimitProjectOntoColumn(command, col0);
    Vector p1 = LimitProjectOntoColumn(command, col1);
    Vector p2 = LimitProjectOntoColumn(command, col2);

    float const angleZ = LimitClampedAcos(MatrixColumn2(*targetFrame), col2);
    float const angleY = LimitClampedAcos(MatrixColumn1(*targetFrame), col1);

    Vector const angularVelocity = obj->GetAngularVelocity();
    Vector const localAngularVelocity = InverseRotateVector(frame, angularVelocity);

    double const angularSpeedXYD = std::sqrt((double)localAngularVelocity.x * localAngularVelocity.x +
                                             (double)localAngularVelocity.y * localAngularVelocity.y);
    float angularSpeedXY = (float)angularSpeedXYD;
    if (angularSpeedXYD < (double)MIN_TURN_ANGULAR_SPEED)
        angularSpeedXY = 0.0f;

    float const angleForCall = (turnAngle < 0.0f) ? 0.0f : turnAngle;
    float const speedForTime = ((double)angularSpeedXY < MIN_TURN_TIME_ANGULAR_SPEED) ? 0.0f : angularSpeedXY;
    float const timeToTurn = obj->GetTimeToAccelerateAngularly(0.0f, 0.0f, speedForTime, angleForCall);

    double reach;
    if (timeToTurn < 0.0f || timeToTurn == 0.0f)
    {
        reach = 0.0;
    }
    else
    {
        float const speedForDistance = ((double)angularSpeedXY < MIN_TURN_TIME_ANGULAR_SPEED) ? 0.0f : angularSpeedXY;
        reach = obj->GetAngularDistanceTravelled(0.0f, 0.0f, speedForDistance, timeToTurn);
    }

    double gate = reach * TURN_REACH_SHARE;
    if (gate < (double)MIN_TURN_REACH)
        gate = (double)MIN_TURN_REACH;

    float planeLimit = 1.0f;
    if ((double)angleZ < gate)
    {
        if (turnAngle == 0.0f)
            planeLimit = 0.0f;
        else
            planeLimit = obj->GetProjectedAxisThrottleXY(turnAngle);
    }

    float ratio = 1.0f;
    if (angleZ < referenceAngle)
        ratio = (float)((double)angleZ / referenceAngle);

    Vector axisThrottle{ 0.0f, 0.0f, 0.0f };
    obj->GetAxisThrottle(axisThrottle);

    Vector const q0 = LimitProjectOntoColumn(axisThrottle, col0);
    Vector const q1 = LimitProjectOntoColumn(axisThrottle, col1);

    Vector commandPlane;
    commandPlane.x = p0.x + p1.x;
    commandPlane.y = p0.y + p1.y;
    commandPlane.z = p0.z + p1.z;
    Vector throttlePlane;
    throttlePlane.x = q0.x + q1.x;
    throttlePlane.y = q0.y + q1.y;
    throttlePlane.z = q0.z + q1.z;

    double const throttlePlaneLen = std::sqrt(((double)throttlePlane.x * throttlePlane.x +
                                               (double)throttlePlane.y * throttlePlane.y) +
                                              (double)throttlePlane.z * throttlePlane.z);
    double const commandPlaneLen = std::sqrt(((double)commandPlane.z * commandPlane.z +
                                              (double)commandPlane.y * commandPlane.y) +
                                             (double)commandPlane.x * commandPlane.x);
    if (commandPlaneLen + AXIS_THROTTLE_MARGIN > throttlePlaneLen)
    {
        double const limit = throttlePlaneLen + AXIS_THROTTLE_MARGIN;
        if ((double)ratio > limit)
            ratio = (float)limit;
    }

    if (ratio > planeLimit)
        ratio = planeLimit;

    float zFactor = 1.0f;
    if (bankBlend)
    {
        double const p2LenSq = ((double)p2.x * p2.x + (double)p2.y * p2.y) + (double)p2.z * p2.z;
        if (p2LenSq > MIN_ROLL_COMMAND_LENGTH_SQUARED)
        {
            Vector normalized;
            VecNormalize3(&p2, &normalized);
            p2 = normalized;
        }

        if (angleY < BANK_BLEND_RAMP_ANGLE)
        {
            double const t = (double)angleY * BANK_BLEND_RAMP_SCALE;
            zFactor = (float)(t * t * BANK_BLEND_PLATEAU);
        }
        else
        {
            zFactor = BANK_BLEND_PLATEAU;
            if (!((double)angleY < (double)HALF_PI_FLOAT))
                zFactor = 1.0f;
        }
    }

    Vector bankPart;
    bankPart.x = p2.x * zFactor;
    bankPart.y = p2.y * zFactor;
    bankPart.z = p2.z * zFactor;
    Vector plane;
    plane.x = p0.x + p1.x;
    plane.y = p0.y + p1.y;
    plane.z = p0.z + p1.z;
    Vector planePart;
    planePart.x = plane.x * ratio;
    planePart.y = plane.y * ratio;
    planePart.z = plane.z * ratio;
    out.x = planePart.x + bankPart.x;
    out.y = planePart.y + bankPart.y;
    out.z = planePart.z + bankPart.z;
    return &out;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x062c47a0
    double BankDot(Vector const& a, Vector const& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    void BankNormalizeOrZero(Vector& v)
    {
        double const length = std::sqrt(((double)v.x * v.x + (double)v.y * v.y) +
                                        (double)v.z * v.z);
        if (length > (double)MIN_DIRECTION_LENGTH)
            v /= (float)length;
        else
            v = Vector{ 0.0f, 0.0f, 0.0f };
    }

    float ComputeBankRollScale(AITarget* elem, Vector const& bankLocal, Vector const& targetDir)
    {
        Vector const ifaceForward3 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        Vector const negForward3{ -ifaceForward3.x, -ifaceForward3.y, -ifaceForward3.z };
        Matrix perpFrame;
        if (!BuildPerpendicularFrame(negForward3, &perpFrame, PERPENDICULAR_FRAME_MAX_COSINE, &targetDir))
            return 0.0f;

        Vector const perpRight = MatrixColumn0(perpFrame);
        Transform const& xform = elem->Iface->GetTransform();
        Vector const localRight = InverseRotateVector(xform.rotation, perpRight);

        Vector rollAxis{ -bankLocal.y, bankLocal.x, 0.0f };
        BankNormalizeOrZero(rollAxis);

        double dot = BankDot(localRight, rollAxis);
        if (dot > 1.0)
            dot = 1.0;
        else if (dot < -1.0)
            dot = -1.0;

        double const bankLength = std::sqrt(((double)bankLocal.z * bankLocal.z +
                                             (double)bankLocal.x * bankLocal.x) +
                                            (double)bankLocal.y * bankLocal.y);
        double const scaled = -dot * bankLength;
        float rollScale = (float)scaled;
        if (scaled < -1.0)
            rollScale = -1.0f;
        if ((double)rollScale > 1.0)
            rollScale = 1.0f;
        return rollScale;
    }
} // namespace

// Changes workingFrame and bankVector so that the ship rolls into a curve. They can change even if
// the result is false.
// Retail: 0x062e37e0
bool ComputeBankedSteeringFrame(AITarget* elem, Vector const& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode)
{
    // Only fighters and freighters bank.
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return false;

    bool steered = false;

    Vector const frameForward = MatrixColumn2(workingFrame);
    Vector const ifaceForward = MatrixColumn2(elem->Iface->GetTransform().rotation);

    Vector bankLocal;
    if (mode != BANK_VECTOR_LOCAL)
    {
        double const aligned = ((double)frameForward.x * ifaceForward.x +
                                (double)frameForward.z * ifaceForward.z) +
                               (double)frameForward.y * ifaceForward.y;
        if (!(aligned < (double)BANK_WORLD_ALIGNED_COSINE))
            return false;
        Transform const& xform = elem->Iface->GetTransform();
        bankLocal = InverseRotateVector(xform.rotation, bankVector);
    }
    else
    {
        bankLocal = bankVector;
    }

    Matrix newFrame = workingFrame;

    Vector const ifaceForward2 = MatrixColumn2(elem->Iface->GetTransform().rotation);
    float const absTargetAlign = (float)(std::fabs(
        ((double)ifaceForward2.x * targetDir.x + (double)ifaceForward2.z * targetDir.z) +
        (double)ifaceForward2.y * targetDir.y));
    Vector const ifaceUp = MatrixColumn1(elem->Iface->GetTransform().rotation);

    // An NPC does not bank for a target below it. A player does.
    bool steer = false;
    if (!(absTargetAlign > STEER_ALIGNED_COSINE))
    {
        double const upDot = ((double)ifaceUp.x * targetDir.x + (double)ifaceUp.z * targetDir.z) +
                             (double)ifaceUp.y * targetDir.y;
        steer = !(upDot < 0.0) || elem->Iface->IsPlayer();
    }

    if (steer)
    {
        steered = true;
        float rollDirSign = bankLocal.y;
        float const rollScale = ComputeBankRollScale(elem, bankLocal, targetDir);

        bool rollSignSet = false;
        float bankAngle = 0.0f;
        double const absRollScale = std::fabs((double)rollScale);
        if (absRollScale > (double)MIN_ROLL_SCALE)
        {
            bankAngle = 0.0f;
            elem->Iface->GetThrottle(bankAngle);
            bankAngle = std::fabs(bankAngle);
            if (bankAngle < MIN_BANK_THROTTLE)
                bankAngle = MIN_BANK_THROTTLE;
            double const maxBank = elem->Iface->GetMaxBankAngle();
            bankAngle = (float)(maxBank * bankAngle * absRollScale);
            if (rollScale < 0.0f)
                bankAngle = -bankAngle;
        }

        float const cosAbsBank = X87CosF(std::fabs((double)bankAngle));

        Vector const ifaceForward4 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        double const absForwardDot = std::fabs(
            ((double)ifaceForward4.z * targetDir.z + (double)ifaceForward4.y * targetDir.y) +
            (double)ifaceForward4.x * targetDir.x);
        if (absForwardDot < (double)NEARLY_PARALLEL_COSINE && absRollScale > (double)MIN_ROLL_SCALE)
        {
            Vector const f5 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector right;
            right.x = (float)((double)f5.z * targetDir.y - (double)f5.y * targetDir.z);
            right.y = (float)((double)f5.x * targetDir.z - (double)f5.z * targetDir.x);
            right.z = (float)((double)f5.y * targetDir.x - (double)f5.x * targetDir.y);

            BankNormalizeOrZero(right);

            Vector const ifaceRight = MatrixColumn0(elem->Iface->GetTransform().rotation);
            Vector rightAgain = right;
            BankNormalizeOrZero(rightAgain);

            double const angleDot = BankDot(rightAgain, ifaceRight);
            float angleCos = (float)angleDot;
            if (angleDot > 1.0)
                angleCos = 1.0f;
            else if (angleCos < -1.0f)
                angleCos = -1.0f;

            newFrame.e[0][0] = right.x;
            newFrame.e[1][0] = right.y;
            newFrame.e[2][0] = right.z;

            Vector const f6 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector up;
            up.x = (float)((double)right.z * f6.y - (double)right.y * f6.z);
            up.y = (float)((double)right.x * f6.z - (double)right.z * f6.x);
            up.z = (float)((double)right.y * f6.x - (double)right.x * f6.y);
            BankNormalizeOrZero(up);

            newFrame.e[0][1] = up.x;
            newFrame.e[1][1] = up.y;
            newFrame.e[2][1] = up.z;
            Vector const f7 = MatrixColumn2(elem->Iface->GetTransform().rotation);
            newFrame.e[0][2] = f7.x;
            newFrame.e[1][2] = f7.y;
            newFrame.e[2][2] = f7.z;

            double const cosBank = X87Cos((double)bankAngle);
            double const sinBank = X87Sin((double)bankAngle);
            for (int row = 0; row < 3; ++row)
            {
                double const old0 = newFrame.e[row][0];
                double const old1 = newFrame.e[row][1];
                newFrame.e[row][0] = (float)(old0 * cosBank + sinBank * old1);
                newFrame.e[row][1] = (float)(cosBank * old1 - old0 * sinBank);
            }

            Vector const ifaceRight2 = MatrixColumn0(elem->Iface->GetTransform().rotation);
            Vector const newRight = MatrixColumn0(newFrame);
            double const rotDot = BankDot(newRight, ifaceRight2);
            float rotCos = (float)rotDot;
            if (rotDot > 1.0)
                rotCos = 1.0f;
            else if (rotCos < -1.0f)
                rotCos = -1.0f;
            float const rotatedAngle = X87AcosF(rotCos);

            float signProbe = 0.0f;
            bool angleTest = true;
            Vector const ifaceUp2 = MatrixColumn1(elem->Iface->GetTransform().rotation);
            double const absUpDot = std::fabs(
                ((double)ifaceUp2.z * targetDir.z + (double)ifaceUp2.y * targetDir.y) +
                (double)ifaceUp2.x * targetDir.x);
            if (absUpDot < (double)NEARLY_PARALLEL_COSINE)
            {
                Vector const u3 = MatrixColumn1(elem->Iface->GetTransform().rotation);
                Vector upCross;
                upCross.x = (float)((double)u3.y * targetDir.z - (double)u3.z * targetDir.y);
                upCross.y = (float)((double)u3.z * targetDir.x - (double)u3.x * targetDir.z);
                upCross.z = (float)((double)u3.x * targetDir.y - (double)u3.y * targetDir.x);

                Vector const f8 = MatrixColumn2(elem->Iface->GetTransform().rotation);
                double const signDot = ((double)f8.z * upCross.z + (double)f8.y * upCross.y) +
                                       (double)f8.x * upCross.x;
                signProbe = (float)signDot;

                if (signDot > 0.0 && rollScale > 0.0f)
                {
                    rollSignSet = true;
                    rollDirSign = 1.0f;
                    angleTest = false;
                }
                else if (signProbe < 0.0f && rollScale < 0.0f)
                {
                    rollSignSet = true;
                    rollDirSign = -1.0f;
                    angleTest = false;
                }
            }

            if (angleTest)
            {
                if (angleCos > cosAbsBank)
                {
                    rollSignSet = true;
                }
                else
                {
                    rollDirSign = -1.0f;
                    if (!(signProbe > 0.0f))
                        rollDirSign = 1.0f;
                }
            }

            float const angularSpeed = elem->Iface->GetAngularSpeedZ(1.0f);
            double const denom =
                (double)(elem->Iface->GetAngularDistanceTravelled(0.0f, angularSpeed, COAST_TIME)) +
                ROLL_BLEND_ANGLE_PAD;

            double blend;
            if (!((double)rotatedAngle < denom))
            {
                blend = 1.0;
            }
            else
            {
                blend = (double)rotatedAngle / denom;
                blend = blend * blend;
                if (blend < (double)MIN_ROLL_BLEND)
                    blend = 0.0;
            }
            double const signedValue = blend * rollDirSign;
            bankLocal.z = rollSignSet ? (float)signedValue : (float)(-signedValue);
        }
        else
        {
            Vector const ifaceRightF = MatrixColumn0(elem->Iface->GetTransform().rotation);
            bankLocal.z = (float)(-BankDot(ifaceRightF, targetDir));
            Vector const ifaceForwardF = MatrixColumn2(elem->Iface->GetTransform().rotation);
            Vector const negForwardF{ -ifaceForwardF.x, -ifaceForwardF.y, -ifaceForwardF.z };
            BuildPerpendicularFrame(negForwardF, &newFrame, PERPENDICULAR_FRAME_MAX_COSINE, &targetDir);
        }
    }

    Vector const tailForward = MatrixColumn2(workingFrame);
    Vector const negTailForward{ -tailForward.x, -tailForward.y, -tailForward.z };
    Transform const& tailXform = elem->Iface->GetTransform();
    Vector const tailUp = MatrixColumn1(newFrame);
    Matrix finalFrame;
    BuildOrientationBasis(finalFrame, tailXform.rotation, negTailForward, &tailUp);
    workingFrame = finalFrame;

    bankVector = RotateVector(elem->Iface->GetTransform().rotation, bankLocal);

    return steered;
}

namespace CmnAiSteer
{
    Vector CachedIfacePosition(SystemManager* sys)
    {
        sys->SelfTarget.RefreshPos();
        return sys->SelfTarget.CachedPos;
    }

    Matrix const* IfaceOrientation(SystemManager* sys)
    {
        return &sys->SelfTarget.Iface->GetTransform().rotation;
    }

    // Retail: 0x062e3730
    void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint)
    {
        Vector hint = upHint;
        Matrix frame;
        Matrix basis;
        if (BuildPerpendicularFrame(relDir, &frame, RELATIVE_DIR_MAX_COSINE, &hint))
        {
            hint.x = frame.e[0][1];
            hint.y = frame.e[1][1];
            hint.z = frame.e[2][1];
            BuildOrientationBasis(basis, reference, relDir, &hint);
        }
        else
        {
            BuildOrientationBasis(basis, reference, relDir, nullptr);
        }
        out = basis;
    }
}

// The shortest turn in world space. outAngle can be null and gets the angle in radians.
// Retail: 0x062e28f0
Vector TurnHelper::GetAngularThrottle(Matrix const& a, Matrix const& b, float* outAngle)
{
    Matrix const transposedA(a.e[0][0], a.e[1][0], a.e[2][0],
                              a.e[0][1], a.e[1][1], a.e[2][1],
                              a.e[0][2], a.e[1][2], a.e[2][2]);

    Matrix const relativeMat = MultiplyMatrices(b, transposedA);

    Quaternion const quat = MatrixToQuaternion(relativeMat);

    float clampedW = quat.w;
    if (quat.w < -1.0f)
        clampedW = -1.0f;
    else if (quat.w > 1.0f)
        clampedW = 1.0f;
    float angle2 = (float)(X87Acos((double)clampedW) * 2.0);

    Vector axis;
    axis.x = X87AsinF(quat.x);
    axis.y = X87AsinF(quat.y);
    double const asinZ = X87Asin((double)quat.z);
    axis.z = (float)asinZ;
    double const axisLenSq = (asinZ * axis.z + (double)axis.x * axis.x) + (double)axis.y * axis.y;
    if (axisLenSq > (double)MIN_TURN_AXIS_LENGTH_SQUARED)
    {
        double const inv = 1.0 / std::sqrt(axisLenSq);
        axis.x = (float)(axis.x * inv);
        axis.y = (float)(axis.y * inv);
        axis.z = (float)(inv * axis.z);
    }

    Vector const localAxis = InverseRotateVector(a, axis);

    Vector scaled = localAxis;
    double const absX = std::fabs((double)localAxis.x);
    double const absY = std::fabs((double)localAxis.y);
    double const maxXY = (absX > absY) ? absX : absY;
    if (maxXY > MIN_TURN_AXIS_XY)
    {
        double const invMax = 1.0 / maxXY;
        scaled.x = (float)(localAxis.x * invMax);
        scaled.y = (float)(invMax * localAxis.y);
    }

    if (std::fabs((double)localAxis.z) > TURN_AXIS_Z_SNAP)
    {
        scaled.z = 1.0f;
        if (!((double)localAxis.z > 0.0))
            scaled.z = -1.0f;
    }

    Vector worldThrottle = RotateVector(a, scaled);

    if (angle2 > PI_FLOAT)
    {
        worldThrottle.x = -worldThrottle.x;
        worldThrottle.y = -worldThrottle.y;
        worldThrottle.z = -worldThrottle.z;
        angle2 = TWO_PI_FLOAT - angle2;
    }
    else if (angle2 < -PI_FLOAT)
    {
        worldThrottle.x = -worldThrottle.x;
        worldThrottle.y = -worldThrottle.y;
        worldThrottle.z = -worldThrottle.z;
        angle2 = angle2 + TWO_PI_FLOAT;
    }

    if (outAngle != nullptr)
        *outAngle = angle2;

    return worldThrottle;
}
