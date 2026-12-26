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
    double BankDot(const Vector& a, const Vector& b);
    void BankNormalizeOrZero(Vector& v);

    float ClampedFloatDot(const Vector& a, const Vector& b)
    {
        const float d = (float)BankDot(a, b);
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
void BuildOrientationBasis(Matrix& out, const Matrix& reference, const Vector& forward, const Vector* upHint)
{
    Matrix result;

    Vector zRaw = -forward;

    const double zRawSq = ((double)zRaw.y * zRaw.y + (double)zRaw.z * zRaw.z) + (double)zRaw.x * zRaw.x;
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
    const float d0 = ClampedFloatDot(right, z);
    const float d1 = ClampedFloatDot(up, z);

    if (std::fabs((double)d1) < (double)NEARLY_PARALLEL_COSINE)
    {
        Vector zScaled = z * d1;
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
        Vector zScaled = z * d0;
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
bool BuildPerpendicularFrame(const Vector& direction, Matrix* outFrame, float dotThreshold, const Vector* reference)
{
    const double lenSqDir = ((double)direction.x * direction.x +
                             (double)direction.y * direction.y) +
                            (double)direction.z * direction.z;
    if (lenSqDir < MIN_FRAME_DIRECTION_LENGTH_SQUARED)
        return false;

    Vector negDir{ -direction.x, -direction.y, -direction.z };
    const double negDirLen = std::sqrt(((double)negDir.x * negDir.x +
                                        (double)negDir.y * negDir.y) +
                                       (double)negDir.z * negDir.z);
    if (negDirLen > (double)MIN_DIRECTION_LENGTH)
        negDir /= (float)negDirLen;
    else
        negDir = Vector{ 0.0f, 0.0f, 0.0f };

    const Vector column2 = negDir;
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
    if (std::fabs(dot) >= (double)dotThreshold)
        return false;

    Vector right;
    right.x = (float)((double)negDir.z * ref.y - (double)negDir.y * ref.z);
    right.y = (float)((double)ref.z * negDir.x - (double)negDir.z * ref.x);
    right.z = (float)((double)negDir.y * ref.x - (double)ref.y * negDir.x);
    const double rightLen = std::sqrt(((double)right.z * right.z +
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
Matrix* BuildRandomSpreadFrame(Matrix& out, const Matrix& reference,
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

    const Quaternion quat0 = MatrixToQuaternion(reference);

    const Vector randomAxis = RandomVector(1.0f);
    const double halfAngle = (double)spreadAngle * 0.5f;
    Quaternion quat1;
    quat1.w = X87CosF(halfAngle);
    const double axisLen = std::sqrt(((double)randomAxis.y * randomAxis.y +
                                      (double)randomAxis.z * randomAxis.z) +
                                     (double)randomAxis.x * randomAxis.x);
    const float axisScale = (float)(X87Sin(halfAngle) / axisLen);
    quat1.x = randomAxis.x * axisScale;
    quat1.y = randomAxis.y * axisScale;
    quat1.z = randomAxis.z * axisScale;

    const Quaternion combined = MultiplyQuaternions(quat0, quat1);

    frame = QuaternionToMatrix(combined);

    working = frame;

    const bool useReferenceUp = bankAngle > 0.0f;

    const Vector forward{ -frame.e[0][2], -frame.e[1][2], -frame.e[2][2] };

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
        const double rollAngle = bankAngle;
        (void)std::rand();

        const float cosRoll = X87CosF(rollAngle);
        const double sinRoll = X87Sin(rollAngle);
        for (int row = 0; row < 3; ++row)
        {
            const double col0 = working.e[row][0];
            const double col1 = working.e[row][1];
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
    Vector LimitProjectOntoColumn(const Vector& source, const Vector& column)
    {
        Vector sourceDir;
        VecNormalize3(&source, &sourceDir);
        Vector columnDir;
        VecNormalize3(&column, &columnDir);
        const float cosine = (float)(ClampedDot3(sourceDir, columnDir));
        const double length = std::sqrt(((double)source.x * source.x +
                                         (double)source.y * source.y) +
                                        (double)source.z * source.z);
        const float scale = (float)(length * cosine);
        Vector projected = columnDir * scale;
        return projected;
    }

    float LimitClampedAcos(const Vector& a, const Vector& b)
    {
        const double dot = ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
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
Vector* LimitAxisThrottleForTurn(Vector& out, const IObjInspect* obj, Vector command,
                                            const Matrix* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend)
{
    if (obj == nullptr)
    {
        out = command;
        return &out;
    }

    const Matrix frame = obj->GetTransform().rotation;

    const Vector col0 = MatrixColumn0(frame);
    const Vector col1 = MatrixColumn1(frame);
    const Vector col2 = MatrixColumn2(frame);

    Vector p0 = LimitProjectOntoColumn(command, col0);
    Vector p1 = LimitProjectOntoColumn(command, col1);
    Vector p2 = LimitProjectOntoColumn(command, col2);

    const float angleZ = LimitClampedAcos(MatrixColumn2(*targetFrame), col2);
    const float angleY = LimitClampedAcos(MatrixColumn1(*targetFrame), col1);

    const Vector angularVelocity = obj->GetAngularVelocity();
    const Vector localAngularVelocity = InverseRotateVector(frame, angularVelocity);

    const double angularSpeedXYD = std::sqrt((double)localAngularVelocity.x * localAngularVelocity.x +
                                             (double)localAngularVelocity.y * localAngularVelocity.y);
    float angularSpeedXY = (float)angularSpeedXYD;
    if (angularSpeedXYD < (double)MIN_TURN_ANGULAR_SPEED)
        angularSpeedXY = 0.0f;

    const float angleForCall = (turnAngle < 0.0f) ? 0.0f : turnAngle;
    const float speedForTime = ((double)angularSpeedXY < MIN_TURN_TIME_ANGULAR_SPEED) ? 0.0f : angularSpeedXY;
    const float timeToTurn = obj->GetTimeToAccelerateAngularly(0.0f, 0.0f, speedForTime, angleForCall);

    double reach;
    if (timeToTurn < 0.0f || timeToTurn == 0.0f)
    {
        reach = 0.0;
    }
    else
    {
        const float speedForDistance = ((double)angularSpeedXY < MIN_TURN_TIME_ANGULAR_SPEED) ? 0.0f : angularSpeedXY;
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

    const Vector q0 = LimitProjectOntoColumn(axisThrottle, col0);
    const Vector q1 = LimitProjectOntoColumn(axisThrottle, col1);

    Vector commandPlane = p0 + p1;
    Vector throttlePlane = q0 + q1;

    const double throttlePlaneLen = std::sqrt(((double)throttlePlane.x * throttlePlane.x +
                                               (double)throttlePlane.y * throttlePlane.y) +
                                              (double)throttlePlane.z * throttlePlane.z);
    const double commandPlaneLen = std::sqrt(((double)commandPlane.z * commandPlane.z +
                                              (double)commandPlane.y * commandPlane.y) +
                                             (double)commandPlane.x * commandPlane.x);
    if (commandPlaneLen + AXIS_THROTTLE_MARGIN > throttlePlaneLen)
    {
        const double limit = throttlePlaneLen + AXIS_THROTTLE_MARGIN;
        if ((double)ratio > limit)
            ratio = (float)limit;
    }

    if (ratio > planeLimit)
        ratio = planeLimit;

    float zFactor = 1.0f;
    if (bankBlend)
    {
        const double p2LenSq = ((double)p2.x * p2.x + (double)p2.y * p2.y) + (double)p2.z * p2.z;
        if (p2LenSq > MIN_ROLL_COMMAND_LENGTH_SQUARED)
        {
            Vector normalized;
            VecNormalize3(&p2, &normalized);
            p2 = normalized;
        }

        if (angleY < BANK_BLEND_RAMP_ANGLE)
        {
            const double t = (double)angleY * BANK_BLEND_RAMP_SCALE;
            zFactor = (float)(t * t * BANK_BLEND_PLATEAU);
        }
        else
        {
            zFactor = BANK_BLEND_PLATEAU;
            if ((double)angleY >= (double)HALF_PI_FLOAT)
                zFactor = 1.0f;
        }
    }

    Vector bankPart = p2 * zFactor;
    Vector plane = p0 + p1;
    Vector planePart = plane * ratio;
    out = planePart + bankPart;
    return &out;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x062c47a0
    double BankDot(const Vector& a, const Vector& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    void BankNormalizeOrZero(Vector& v)
    {
        const double length = std::sqrt(((double)v.x * v.x + (double)v.y * v.y) +
                                        (double)v.z * v.z);
        if (length > (double)MIN_DIRECTION_LENGTH)
            v /= (float)length;
        else
            v = Vector{ 0.0f, 0.0f, 0.0f };
    }

    float ComputeBankRollScale(const AITarget* elem, const Vector& bankLocal, const Vector& targetDir)
    {
        const Vector ifaceForward3 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        const Vector negForward3{ -ifaceForward3.x, -ifaceForward3.y, -ifaceForward3.z };
        Matrix perpFrame;
        if (!BuildPerpendicularFrame(negForward3, &perpFrame, PERPENDICULAR_FRAME_MAX_COSINE, &targetDir))
            return 0.0f;

        const Vector perpRight = MatrixColumn0(perpFrame);
        const Transform& xform = elem->Iface->GetTransform();
        const Vector localRight = InverseRotateVector(xform.rotation, perpRight);

        Vector rollAxis{ -bankLocal.y, bankLocal.x, 0.0f };
        BankNormalizeOrZero(rollAxis);

        double dot = BankDot(localRight, rollAxis);
        if (dot > 1.0)
            dot = 1.0;
        else if (dot < -1.0)
            dot = -1.0;

        const double bankLength = std::sqrt(((double)bankLocal.z * bankLocal.z +
                                             (double)bankLocal.x * bankLocal.x) +
                                            (double)bankLocal.y * bankLocal.y);
        const double scaled = -dot * bankLength;
        float rollScale = (float)scaled;
        if (scaled < -1.0)
            rollScale = -1.0f;
        if ((double)rollScale > 1.0)
            rollScale = 1.0f;
        return rollScale;
    }
} // namespace

// Helpers local to this file.
namespace
{
    // The order of the additions differs from that of BankDot, and with it the rounding.
    double DotXZY(const Vector& a, const Vector& b)
    {
        return ((double)a.x * b.x + (double)a.z * b.z) + (double)a.y * b.y;
    }

    // The angle in radians by which the ship leans into the curve. It grows with the throttle and
    // with rollScale, whose sign it has.
    float GetBankAngle(const IObjInspect* ship, float rollScale)
    {
        const double absRollScale = std::fabs((double)rollScale);
        if (absRollScale <= (double)MIN_ROLL_SCALE)
            return 0.0f;

        float throttle = 0.0f;
        ship->GetThrottle(throttle);
        throttle = std::fabs(throttle);
        if (throttle < MIN_BANK_THROTTLE)
            throttle = MIN_BANK_THROTTLE;
        const double maxBank = ship->GetMaxBankAngle();
        const float bankAngle = (float)(maxBank * throttle * absRollScale);
        return rollScale < 0.0f ? -bankAngle : bankAngle;
    }

    // Turns the x and y axes of frame about its z axis. angle is in radians.
    void RollFrame(Matrix& frame, float angle)
    {
        const double cosine = X87Cos((double)angle);
        const double sine = X87Sin((double)angle);
        for (int row = 0; row < 3; ++row)
        {
            const double x = frame.e[row][0];
            const double y = frame.e[row][1];
            frame.e[row][0] = (float)(x * cosine + sine * y);
            frame.e[row][1] = (float)(cosine * y - x * sine);
        }
    }

    // The direction of the roll command, 1 or -1. A ship that is closer to level flight than the
    // bank angle rolls with yawCommand instead.
    float GetRollDirection(const Matrix& shipFrame, const Vector& targetDir, float rollScale,
                           bool closerThanBankAngle, float yawCommand)
    {
        float side = 0.0f;
        const Vector shipY = MatrixColumn1(shipFrame);
        if (std::fabs(BankDot(shipY, targetDir)) < (double)NEARLY_PARALLEL_COSINE)
        {
            Vector sideAxis;
            VecCross3(&sideAxis, &shipY, &targetDir);
            const double exactSide = BankDot(MatrixColumn2(shipFrame), sideAxis);
            side = (float)exactSide;
            if (exactSide > 0.0 && rollScale > 0.0f)
                return 1.0f;
            if (side < 0.0f && rollScale < 0.0f)
                return -1.0f;
        }
        if (closerThanBankAngle)
            return yawCommand;
        return side > 0.0f ? 1.0f : -1.0f;
    }

    // The strength of the roll command, 0 to 1. It falls when less than the angle remains that the
    // ship needs to stop its roll.
    double GetRollStrength(const IObjInspect* ship, float remainingAngle)
    {
        const float angularSpeed = ship->GetAngularSpeedZ(1.0f);
        const double stopAngle =
            (double)(ship->GetAngularDistanceTravelled(0.0f, angularSpeed, COAST_TIME)) +
            ROLL_BLEND_ANGLE_PAD;
        if ((double)remainingAngle >= stopAngle)
            return 1.0;
        const double share = (double)remainingAngle / stopAngle;
        const double strength = share * share;
        return strength < (double)MIN_ROLL_BLEND ? 0.0 : strength;
    }

    // Makes the frame of the ship leaning into the curve and the roll command that leads to it.
    void BankIntoCurve(const IObjInspect* ship, const Vector& targetDir, float rollScale, float bankAngle,
                       Matrix& outFrame, Vector& bankLocal)
    {
        const Matrix& shipFrame = ship->GetTransform().rotation;
        const Vector shipX = MatrixColumn0(shipFrame);
        const Vector shipZ = MatrixColumn2(shipFrame);

        // Without a bank the x axis is at right angles to the direction of the target.
        Vector right;
        VecCross3(&right, &targetDir, &shipZ);
        BankNormalizeOrZero(right);
        Vector up;
        VecCross3(&up, &shipZ, &right);
        BankNormalizeOrZero(up);
        outFrame = Matrix(right.x, up.x, shipZ.x,
                          right.y, up.y, shipZ.y,
                          right.z, up.z, shipZ.z);
        RollFrame(outFrame, bankAngle);

        // The second normalization changes the last bits.
        BankNormalizeOrZero(right);
        const bool closerThanBankAngle =
            ClampedFloatDot(right, shipX) > X87CosF(std::fabs((double)bankAngle));
        const float remainingAngle = X87AcosF(ClampedFloatDot(MatrixColumn0(outFrame), shipX));
        const float direction = GetRollDirection(shipFrame, targetDir, rollScale,
                                                 closerThanBankAngle, bankLocal.y);
        bankLocal.z = (float)(GetRollStrength(ship, remainingAngle) * direction);
    }
} // namespace

// Changes workingFrame and bankVector so that the ship rolls into a curve. They can change even if
// the result is false.
// Retail: 0x062e37e0
bool ComputeBankedSteeringFrame(AITarget* elem, const Vector& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode)
{
    // Only fighters and freighters bank.
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return false;

    // The ship flies along its negative z axis.
    const IObjInspect* const ship = elem->Iface;
    const Matrix& shipFrame = ship->GetTransform().rotation;
    const Vector shipZ = MatrixColumn2(shipFrame);
    const Vector wantedZ = MatrixColumn2(workingFrame);

    Vector bankLocal = bankVector;
    if (mode != BANK_VECTOR_LOCAL)
    {
        if (DotXZY(wantedZ, shipZ) >= (double)BANK_WORLD_ALIGNED_COSINE)
            return false;
        bankLocal = InverseRotateVector(shipFrame, bankVector);
    }

    // An NPC does not bank for a target below it. A player does.
    bool steer = false;
    const float targetAlign = (float)(std::fabs(DotXZY(shipZ, targetDir)));
    if (targetAlign <= STEER_ALIGNED_COSINE)
        steer = DotXZY(MatrixColumn1(shipFrame), targetDir) >= 0.0 || ship->IsPlayer();

    Matrix newFrame = workingFrame;
    if (steer)
    {
        const float rollScale = ComputeBankRollScale(elem, bankLocal, targetDir);
        const float bankAngle = GetBankAngle(ship, rollScale);
        if (std::fabs(BankDot(shipZ, targetDir)) < (double)NEARLY_PARALLEL_COSINE &&
            std::fabs((double)rollScale) > (double)MIN_ROLL_SCALE)
        {
            BankIntoCurve(ship, targetDir, rollScale, bankAngle, newFrame, bankLocal);
        }
        else
        {
            // Rolls the y axis towards the target.
            bankLocal.z = (float)(-BankDot(MatrixColumn0(shipFrame), targetDir));
            BuildPerpendicularFrame(-shipZ, &newFrame, PERPENDICULAR_FRAME_MAX_COSINE, &targetDir);
        }
    }

    const Vector upHint = MatrixColumn1(newFrame);
    Matrix finalFrame;
    BuildOrientationBasis(finalFrame, shipFrame, -wantedZ, &upHint);
    workingFrame = finalFrame;

    bankVector = RotateVector(shipFrame, bankLocal);
    return steer;
}

namespace CmnAiSteer
{
    Vector CachedIfacePosition(SystemManager* sys)
    {
        return sys->SelfTarget.Position();
    }

    const Matrix* IfaceOrientation(const SystemManager* sys)
    {
        return &sys->SelfTarget.Iface->GetTransform().rotation;
    }

    // Retail: 0x062e3730
    void SteeringFrameFromRelativeDir(Matrix& out, const Matrix& reference, const Vector& relDir, const Vector& upHint)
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
Vector TurnHelper::GetAngularThrottle(const Matrix& a, const Matrix& b, float* outAngle)
{
    const Matrix transposedA(a.e[0][0], a.e[1][0], a.e[2][0],
                              a.e[0][1], a.e[1][1], a.e[2][1],
                              a.e[0][2], a.e[1][2], a.e[2][2]);

    const Matrix relativeMat = MultiplyMatrices(b, transposedA);

    const Quaternion quat = MatrixToQuaternion(relativeMat);

    float clampedW = quat.w;
    if (quat.w < -1.0f)
        clampedW = -1.0f;
    else if (quat.w > 1.0f)
        clampedW = 1.0f;
    float angle2 = (float)(X87Acos((double)clampedW) * 2.0);

    Vector axis;
    axis.x = X87AsinF(quat.x);
    axis.y = X87AsinF(quat.y);
    const double asinZ = X87Asin((double)quat.z);
    axis.z = (float)asinZ;
    const double axisLenSq = (asinZ * axis.z + (double)axis.x * axis.x) + (double)axis.y * axis.y;
    if (axisLenSq > (double)MIN_TURN_AXIS_LENGTH_SQUARED)
    {
        const double inv = 1.0 / std::sqrt(axisLenSq);
        axis.x = (float)(axis.x * inv);
        axis.y = (float)(axis.y * inv);
        axis.z = (float)(inv * axis.z);
    }

    const Vector localAxis = InverseRotateVector(a, axis);

    Vector scaled = localAxis;
    const double absX = std::fabs((double)localAxis.x);
    const double absY = std::fabs((double)localAxis.y);
    const double maxXY = (absX > absY) ? absX : absY;
    if (maxXY > MIN_TURN_AXIS_XY)
    {
        const double invMax = 1.0 / maxXY;
        scaled.x = (float)(localAxis.x * invMax);
        scaled.y = (float)(invMax * localAxis.y);
    }

    if (std::fabs((double)localAxis.z) > TURN_AXIS_Z_SNAP)
    {
        scaled.z = 1.0f;
        if ((double)localAxis.z <= 0.0)
            scaled.z = -1.0f;
    }

    Vector worldThrottle = RotateVector(a, scaled);

    if (angle2 > PI_FLOAT)
    {
        worldThrottle = -worldThrottle;
        angle2 = TWO_PI_FLOAT - angle2;
    }
    else if (angle2 < -PI_FLOAT)
    {
        worldThrottle = -worldThrottle;
        angle2 = angle2 + TWO_PI_FLOAT;
    }

    if (outAngle != nullptr)
        *outAngle = angle2;

    return worldThrottle;
}
