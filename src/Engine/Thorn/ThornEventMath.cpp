// Math functions of the Thorn event playback: axis frames and the interpolation of light, position
// and attachment.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "ThornMath.h"
#include "X86Math/X86Math.h"

#include <cstring>

// Helpers local to this file.
namespace
{
    // Result can be a or b.
    // Retail: 0x06f2ecc0
    void Cross3(Vector* result, const Vector* a, const Vector* b)
    {
        const float x = a->y * b->z - a->z * b->y;
        const float y = a->z * b->x - b->z * a->x;
        const float z = a->x * b->y - a->y * b->x;
        *result = {x, y, z};
    }

    void WriteColumn(Matrix* m9, int col, const Vector* v)
    {
        m9->e[0][col] = v->x;
        m9->e[1][col] = v->y;
        m9->e[2][col] = v->z;
    }

    void ReadColumn(const Matrix* m9, int col, Vector* v)
    {
        *v = {m9->e[0][col], m9->e[1][col], m9->e[2][col]};
    }

    // Up x front. The first basis takes the operands of x in the other order.
    void CrossAxisSide3(Vector* result, const Vector* up, const Vector* front, bool initial)
    {
        const float* lastLeft = initial ? &front->y : &up->z;
        const float* lastRight = initial ? &up->z : &front->y;
        result->z = front->y * up->x - up->y * front->x;
        result->y = up->z * front->x - front->z * up->x;
        result->x = front->z * up->y - *lastLeft * *lastRight;
    }

    // Dir x side.
    void CrossAxisUp3(Vector* result, const Vector* dir, const Vector* side)
    {
        result->z = side->y * dir->x - dir->y * side->x;
        result->y = dir->z * side->x - side->z * dir->x;
        result->x = side->z * dir->y - side->y * dir->z;
    }

    bool AxisDotNotGreater(const Vector* up, const Vector* dir)
    {
        const double threshold = 0.99;
        return !(up->z * dir->z + up->y * dir->y + up->x * dir->x > threshold ||
                 up->z * dir->z + up->y * dir->y + up->x * dir->x < -threshold);
    }

    bool IsLightInterpolationComplete(const float* u)
    {
        return *u >= 1.0f;
    }

    void InterpolateLightDirection(Vector* out, const Vector* from, const Vector* to, const float* u)
    {
        const float deltaX = (to->x - from->x) * *u;
        const float differenceZ = to->z - from->z;
        out->x = deltaX + from->x;
        out->y = (to->y - from->y) * *u + from->y;
        out->z = differenceZ * *u + from->z;
    }

    // Writes the vector to the column of the axis, also for a negative axis, and marks the column.
    // An unset axis writes nothing.
    void WriteAxisColumn(Matrix* out9, unsigned axis, const Vector* vector, bool (&written)[3])
    {
        int column;
        switch (axis)
        {
        case THORN_AXIS_X:
        case THORN_AXIS_NEG_X:
            column = 0;
            break;
        case THORN_AXIS_Y:
        case THORN_AXIS_NEG_Y:
            column = 1;
            break;
        case THORN_AXIS_Z:
        case THORN_AXIS_NEG_Z:
            column = 2;
            break;
        default:
            return;
        }
        WriteColumn(out9, column, vector);
        written[column] = true;
    }
} // namespace

void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12)
{
    const Transform inverse = InvertTransform(*csys);
    *xform12 = MultiplyTransforms(inverse, *xform12);
}

// A frame whose front axis points in the direction. The axes are ThornAxis values.
// Retail: 0x06f2e440
void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                    const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis)
{
    static const Vector AXIS_TABLE[6] = {
        {1.0f, 0.0f, 0.0f},  {0.0f, 1.0f, 0.0f},  {0.0f, 0.0f, 1.0f},
        {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};

    int upIdx = THORN_AXIS_Y;
    int frontIdx = THORN_AXIS_Z;
    // Without an up axis of the scene, its front axis is not used either.
    if (sceneUpAxis != nullptr && *sceneUpAxis != THORN_AXIS_UNSET)
    {
        upIdx = (int)(*sceneUpAxis);
        if (sceneFrontAxis != nullptr && *sceneFrontAxis != THORN_AXIS_UNSET)
            frontIdx = (int)(*sceneFrontAxis);
    }

    const Vector tableFront = AXIS_TABLE[frontIdx];
    const Vector tableUp = AXIS_TABLE[upIdx];
    Vector tableSide;
    CrossAxisSide3(&tableSide, &tableUp, &tableFront, true);

    Vector dir = *direction;
    ThornMath::Normalize(dir);

    Vector upVec = tableUp;

    if (frontAxis > THORN_AXIS_Z)
        NegateVector3(&dir, &dir);
    if (upAxis > THORN_AXIS_Z)
        NegateVector3(&upVec, &upVec);

    Vector orthoUp;
    Vector side;
    if (AxisDotNotGreater(&upVec, &dir))
    {
        CrossAxisSide3(&side, &upVec, &dir, false);
        ThornMath::Normalize(side);
        CrossAxisUp3(&orthoUp, &dir, &side);
        ThornMath::Normalize(orthoUp);
    }
    else
    {
        // The direction is nearly parallel to the up axis.
        CrossAxisUp3(&orthoUp, &dir, &tableSide);
        ThornMath::Normalize(orthoUp);
        CrossAxisSide3(&side, &orthoUp, &dir, false);
        ThornMath::Normalize(side);
    }

    bool written[3] = {};
    WriteAxisColumn(out9, frontAxis, &dir, written);
    WriteAxisColumn(out9, upAxis, &orthoUp, written);

    if (!written[0])
    {
        Vector colY;
        Vector colZ;
        Vector colX;
        colZ = {out9->e[0][2], out9->e[1][2], out9->e[2][2]};
        ReadColumn(out9, 1, &colY);
        Cross3(&colX, &colY, &colZ);
        ThornMath::Normalize(colX);
        WriteColumn(out9, 0, &colX);
        return;
    }
    if (written[1])
    {
        Vector colX;
        Vector colY;
        Vector colZ;
        ReadColumn(out9, 1, &colY);
        ReadColumn(out9, 0, &colX);
        Cross3(&colZ, &colX, &colY);
        ThornMath::Normalize(colZ);
        WriteColumn(out9, 2, &colZ);
        return;
    }
    Vector colX;
    Vector colZ;
    Vector colY;
    ReadColumn(out9, 0, &colX);
    ReadColumn(out9, 2, &colZ);
    Cross3(&colY, &colZ, &colX);
    ThornMath::Normalize(colY);
    WriteColumn(out9, 1, &colY);
}

void CopyLightProps(ThornLightProps* dst, const ThornLightProps* src)
{
    if (dst == nullptr || src == nullptr)
        return;
    *dst = *src;
}

// Out holds the current properties and receives the ones selected by the mask.
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, const volatile int* maskOwner, const float* u)
{
    int mask = *maskOwner;
    if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
        out->D3d.Range = ThornMath::LerpFloat(capture->D3d.Range, target->D3d.Range, *u);
    if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
        out->D3d.Phi = ThornMath::LerpFloat(capture->D3d.Phi, target->D3d.Phi, *u);
    if ((mask & THORN_LIGHT_BIT_TYPE) != 0 && IsLightInterpolationComplete(u))
        out->D3d.Type = target->D3d.Type;
    if ((mask & THORN_LIGHT_BIT_THETA) != 0)
        out->D3d.Theta = ThornMath::LerpFloat(capture->D3d.Theta, target->D3d.Theta, *u);
    if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Specular[index] =
                ThornMath::LerpFloat(capture->D3d.Specular[index], target->D3d.Specular[index], *u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Ambient[index] =
                ThornMath::LerpFloat(capture->D3d.Ambient[index], target->D3d.Ambient[index], *u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Diffuse[index] =
                ThornMath::LerpFloat(capture->D3d.Diffuse[index], target->D3d.Diffuse[index], *u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_ATTEN) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Attenuation[index] =
                ThornMath::LerpFloat(capture->D3d.Attenuation[index], target->D3d.Attenuation[index], *u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
    {
        out->Color[0] = ThornMath::LerpInteger(capture->Color[0], target->Color[0], *u);
        out->Color[1] = ThornMath::LerpInteger(capture->Color[1], target->Color[1], *u);
        out->Color[2] = ThornMath::LerpInteger(capture->Color[2], target->Color[2], *u);
    }
    mask = *maskOwner;
    if ((mask & THORN_LIGHT_BIT_INFINITE) != 0 && IsLightInterpolationComplete(u))
        out->Infinite = target->Infinite;
    if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        InterpolateLightDirection(&out->Direction, &capture->Direction, &target->Direction, u);
    if ((mask & THORN_LIGHT_BIT_ON) != 0 && IsLightInterpolationComplete(u))
        out->On = target->On;
}

void LerpSpatialPosition(Vector* resultPosition, const Vector* from, const Vector* to, const float* scale)
{
    resultPosition->x = (to->x - from->x) * *scale + from->x;
    resultPosition->y = (to->y - from->y) * *scale + from->y;
    resultPosition->z = (to->z - from->z) * *scale + from->z;
}

// Applied is the angle turned so far, delta the change of this tick.
void AccumulateAxisDelta(const float* animT, const float* angle, float* applied, float* delta)
{
    *delta = *animT * *angle - *applied;
    *applied = (*animT * *angle - *applied) + *applied;
}

// Turns the captured orientation about the event's axis. A positive axis turns before it, a
// negative one after it. An unset axis leaves the orientation unchanged.
void ApplyAxisRotation(Matrix* orient9, const Quaternion& baseQuat4, int axisID, float deltaDeg)
{
    const unsigned int kind = (unsigned int)axisID;
    Matrix rot = ThornMath::AxisRotation(kind, deltaDeg);

    Matrix const base9 = QuaternionToMatrix(baseQuat4);
    if (kind <= THORN_AXIS_Z)
        *orient9 = MultiplyMatrices(rot, base9);
    else
        *orient9 = MultiplyMatrices(base9, rot);
}

void AddAttachOffset(Vector* result, const Vector* childPosition, const Vector* offsetVector, bool reverseStores)
{
    if (reverseStores)
    {
        result->z = childPosition->z + offsetVector->z;
        result->y = childPosition->y + offsetVector->y;
        result->x = childPosition->x + offsetVector->x;
    }
    else
    {
        result->x = childPosition->x + offsetVector->x;
        result->y = childPosition->y + offsetVector->y;
        result->z = childPosition->z + offsetVector->z;
    }
}

// False when both points are the same.
bool BuildAttachLookDirection(Vector* directionOut, const Vector* target, const Vector* origin)
{
    directionOut->x = target->x - origin->x;
    directionOut->y = target->y - origin->y;
    directionOut->z = target->z - origin->z;
    return !(directionOut->x * directionOut->x + (target->y - origin->y) * (target->y - origin->y) +
             (target->z - origin->z) * (target->z - origin->z) <= 0.0f);
}

void InitializeEventFrameWords(Matrix* frame)
{
    static const unsigned int words[9] = {
        THORN_FLOAT_ONE_BITS, 0u, 0u, 0u, THORN_FLOAT_ONE_BITS, 0u, 0u, 0u, THORN_FLOAT_ONE_BITS};
    std::memcpy(frame, words, sizeof(words));
}
