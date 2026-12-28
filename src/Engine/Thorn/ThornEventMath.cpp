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
    bool AxisDotNotGreater(const Vector* up, const Vector* dir)
    {
        const double threshold = 0.99;
        return !(up->z * dir->z + up->y * dir->y + up->x * dir->x > threshold ||
                 up->z * dir->z + up->y * dir->y + up->x * dir->x < -threshold);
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
        SetMatrixColumn(*out9, column, *vector);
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
    const Vector tableSide = Cross(tableUp, tableFront);

    Vector dir = *direction;
    ThornMath::Normalize(dir);

    Vector upVec = tableUp;

    if (frontAxis > THORN_AXIS_Z)
        dir = -dir;
    if (upAxis > THORN_AXIS_Z)
        upVec = -upVec;

    Vector orthoUp;
    Vector side;
    if (AxisDotNotGreater(&upVec, &dir))
    {
        side = Cross(upVec, dir);
        ThornMath::Normalize(side);
        orthoUp = Cross(dir, side);
        ThornMath::Normalize(orthoUp);
    }
    else
    {
        // The direction is nearly parallel to the up axis.
        orthoUp = Cross(dir, tableSide);
        ThornMath::Normalize(orthoUp);
        side = Cross(orthoUp, dir);
        ThornMath::Normalize(side);
    }

    bool written[3] = {};
    WriteAxisColumn(out9, frontAxis, &dir, written);
    WriteAxisColumn(out9, upAxis, &orthoUp, written);

    // The missing column is at right angles to the other two.
    const int missing = !written[0] ? 0 : written[1] ? 2 : 1;
    Vector column = Cross(GetMatrixColumn(*out9, (missing + 1) % 3), GetMatrixColumn(*out9, (missing + 2) % 3));
    ThornMath::Normalize(column);
    SetMatrixColumn(*out9, missing, column);
}

// Out holds the current properties and receives the ones selected by the mask.
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, int mask, float u)
{
    if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
        out->D3d.Range = ThornMath::LerpFloat(capture->D3d.Range, target->D3d.Range, u);
    if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
        out->D3d.Phi = ThornMath::LerpFloat(capture->D3d.Phi, target->D3d.Phi, u);
    if ((mask & THORN_LIGHT_BIT_TYPE) != 0 && u >= 1.0f)
        out->D3d.Type = target->D3d.Type;
    if ((mask & THORN_LIGHT_BIT_THETA) != 0)
        out->D3d.Theta = ThornMath::LerpFloat(capture->D3d.Theta, target->D3d.Theta, u);
    if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Specular[index] =
                ThornMath::LerpFloat(capture->D3d.Specular[index], target->D3d.Specular[index], u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Ambient[index] =
                ThornMath::LerpFloat(capture->D3d.Ambient[index], target->D3d.Ambient[index], u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Diffuse[index] =
                ThornMath::LerpFloat(capture->D3d.Diffuse[index], target->D3d.Diffuse[index], u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_ATTEN) != 0)
    {
        for (int index = 0; index < 3; ++index)
        {
            out->D3d.Attenuation[index] =
                ThornMath::LerpFloat(capture->D3d.Attenuation[index], target->D3d.Attenuation[index], u);
        }
    }
    if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
    {
        out->Color[0] = ThornMath::LerpInteger(capture->Color[0], target->Color[0], u);
        out->Color[1] = ThornMath::LerpInteger(capture->Color[1], target->Color[1], u);
        out->Color[2] = ThornMath::LerpInteger(capture->Color[2], target->Color[2], u);
    }
    if ((mask & THORN_LIGHT_BIT_INFINITE) != 0 && u >= 1.0f)
        out->Infinite = target->Infinite;
    if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        out->Direction = LerpSpatialPosition(capture->Direction, target->Direction, u);
    if ((mask & THORN_LIGHT_BIT_ON) != 0 && u >= 1.0f)
        out->On = target->On;
}

Vector LerpSpatialPosition(const Vector& from, const Vector& to, float scale)
{
    Vector position;
    position.x = (to.x - from.x) * scale + from.x;
    position.y = (to.y - from.y) * scale + from.y;
    position.z = (to.z - from.z) * scale + from.z;
    return position;
}

float AccumulateAxisDelta(float progress, float angle, float& applied)
{
    const float delta = progress * angle - applied;
    applied = (progress * angle - applied) + applied;
    return delta;
}

// Turns the captured orientation about the event's axis. A positive axis turns before it, a
// negative one after it. An unset axis leaves the orientation unchanged.
Matrix ApplyAxisRotation(const Quaternion& baseQuat4, int axisID, float deltaDeg)
{
    const unsigned int kind = (unsigned int)axisID;
    Matrix rot = ThornMath::AxisRotation(kind, deltaDeg);

    Matrix const base9 = QuaternionToMatrix(baseQuat4);
    if (kind <= THORN_AXIS_Z)
        return MultiplyMatrices(rot, base9);
    return MultiplyMatrices(base9, rot);
}

// False when both points are the same.
bool BuildAttachLookDirection(Vector* directionOut, const Vector& target, const Vector& origin)
{
    *directionOut = target - origin;
    return directionOut->x * directionOut->x + (target.y - origin.y) * (target.y - origin.y) +
           (target.z - origin.z) * (target.z - origin.z) > 0.0f;
}
