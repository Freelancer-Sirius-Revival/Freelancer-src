// Geometry and steering functions that the AI source files share.

#pragma once

#include "Common/AISteer.h"
#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/VectorOps.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"
#include "Decomp/BitCast.h"
#include "Math/VectorX87.h"

#include <cmath>
#include <cstring>

// An estimate of the square root of lenSq. The rounding reaches the movement of the ships.
inline double FastLength(double lenSq)
{
    const float lenSqImage = (float)lenSq;
    int bits = BitCast<int>(lenSqImage);
    bits = FAST_INV_SQRT_SEED - (bits >> 1);
    const float guess = BitCast<float>(bits);
    const double refined = (1.5f - (double)guess * guess * lenSq * 0.5f) * guess;
    return refined * lenSq;
}

// The names give the order of the additions. It decides the last bit, which reaches the movement
// of the ships.
inline double DotZyx(const Vector& a, const Vector& b)
{
    return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
}

inline double LengthSquaredZyx(const Vector& v)
{
    return DotZyx(v, v);
}

inline double DistanceSquaredZyx(const Vector& a, const Vector& b)
{
    const double dx = (double)a.x - b.x;
    const double dy = (double)a.y - b.y;
    const double dz = (double)a.z - b.z;
    return (dz * dz + dy * dy) + dx * dx;
}

inline double DistanceSquaredXzy(const Vector& a, const Vector& b)
{
    const double dx = (double)a.x - b.x;
    const double dy = (double)a.y - b.y;
    const double dz = (double)a.z - b.z;
    return (dx * dx + dz * dz) + dy * dy;
}

// An estimate, up to 0.2% too low.
inline double FastDistance(const Vector& a, const Vector& b)
{
    return FastLength(DistanceSquaredZyx(a, b));
}

// Advances timer by dt. True once per period, in seconds. The rest of the time stays in timer.
inline bool AdvancePeriodicTimer(float& timer, float dt, float period)
{
    const double sum = (double)dt + (double)timer;
    timer = (float)sum;
    if (sum > (double)period)
    {
        timer = (float)std::fmod((double)timer, (double)period);
        return true;
    }
    return false;
}

// v must not be the zero vector.
inline void NormalizeZyx(Vector& v)
{
    const double inv = 1.0 / std::sqrt(LengthSquaredZyx(v));
    v.x = (float)(v.x * inv);
    v.y = (float)(v.y * inv);
    v.z = (float)(v.z * inv);
}

// length is the length of v. A vector of 0.01 or shorter becomes zero.
inline void DivideByLengthOrZero(Vector& v, double length)
{
    if (length > VECTOR_NORMALIZE_MIN_LENGTH)
        v /= (float)length;
    else
        v = Vector{ 0.0f, 0.0f, 0.0f };
}

inline double ClampCos11(double v)
{
    if (v > 1.0f)
        return 1.0f;
    if (v < -1.0f)
        return -1.0f;
    return v;
}

// Retail: 0x062e1630
inline double ClampedDot3(const Vector& a, const Vector& b)
{
    return ClampCos11(DotZyx(a, b));
}

inline Matrix MatrixFromColumns(const Vector& x, const Vector& y, const Vector& z)
{
    return Matrix(x.x, y.x, z.x,
                  x.y, y.y, z.y,
                  x.z, y.z, z.z);
}

Vector CachedIfacePosition(SystemManager* sys);
const Matrix* IfaceOrientation(const SystemManager* sys);

void SteeringFrameFromRelativeDir(Matrix& out, const Matrix& reference, const Vector& relDir, const Vector& upHint);

// An attitude up to this is hostile.
constexpr float HOSTILE_ATTITUDE = -0.6f;

// In seconds, long enough for a ship to come to rest.
constexpr float COAST_TIME = 1000.0f;

// In metres.
constexpr float ZONE_PROBE_RADIUS = 20.0f;

// The order of the values in a box of six floats.
enum AabbIndex
{
    AABB_MIN_X = 0,
    AABB_MAX_X = 1,
    AABB_MIN_Y = 2,
    AABB_MAX_Y = 3,
    AABB_MIN_Z = 4,
    AABB_MAX_Z = 5,
};

bool RaySphereIntersect(const Vector& rayOrigin, const Vector& rayDir, const Vector& sphereCenter, const float& radius, float* outT);

// The box is centred at the origin. tMin and tMax are the range on the ray, which gets shorter.
bool RayAABBIntersect(const Vector& localOrigin, const Vector& localDir, const Vector& halfExtent, float& tMin, float& tMax);

enum RayBoxHit
{
    RAY_BOX_MISS = 0,
    RAY_BOX_INSIDE = 1,   // only the exit is known
    RAY_BOX_ENTER = 2,    // entry and exit
};
// outPoints needs room for two points.
bool RayOrientedBoxIntersect(const Vector& rayOrigin, const Vector& rayDir, const OrientedBox& box, int* outHitType, Vector* outPoints);

// aabbMinMax has the order of AabbIndex.
bool RayTransformedBoxNearestHit(const Vector& rayOrigin, const Vector& rayDir,
                                            const Transform& xform, const float* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside);

// Makes dir a unit vector unless alreadyNormalized is set.
void BuildPerpendicularBasis(Vector* outTangent, Vector* outBitangent, Vector* dir, bool alreadyNormalized);

// The capsule goes from segStart to segStart + segDir. Returns the number of hits.
int RaySegmentCapsuleIntersect(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, float* outT);

bool RaySegmentCapsuleFirstHit(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, Vector* outPoint);

// The capsule goes from segStart to segStart + segDir.
bool PointInCapsule(const Vector& point, float radius, const Vector& segStart, const Vector& segDir);

bool SweptSphereCollisionTime(float radiusA, const Vector& a0, const Vector& a1,
                                          float radiusB, const Vector& b0, const Vector& b1, float* outT);

// Both return 0 for null.
double BearingAngleToIface(const IObjInspect* self, const IObjInspect* target);

double BearingAngleToPoint(const IObjInspect* self, const Vector& comparisonPoint);

// out has the columns right, up and -forward.
void BuildOrientationBasis(Matrix& out, const Matrix& reference, const Vector& forward, const Vector* upHint);

Matrix* BuildRandomSpreadFrame(Matrix& out, const Matrix& reference,
                                          float spreadAngle, float bankAngle);

// The boxes have the order of AabbIndex.
bool TransformedBoxesIntersect(const Transform& xformA, const float* aabbA, const Transform& xformB, const float* aabbB);

bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold);
double GetInterceptClearance(AITarget* elem, AITarget* target);

// For callers that have no AITarget for the target.
bool IsWithinInterceptRangeOfIface(AITarget* elem, const IObjInspect* targetIface, float threshold);

double GetInterceptClearanceOfIface(AITarget* elem, const IObjInspect* targetIface);

// The cone points forward from iface. cosThreshold is the cosine of half its angle.
bool IsPointOutsideHeadingCone(const Vector& point, const IObjInspect* iface,
                                          float cosThreshold);

bool IsAlignedAndOutsideHeadingCone(AITarget* elem, const IObjInspect* targetIface,
                                    float cosThreshold);

double EstimateLeadInterceptDistance(AITarget* self, const IObjInspect* target);

double GetSignedRadialClearanceToPoint(AITarget* elem, const Vector& point);

bool IsTargetCoAlignedAndBehind(AITarget* target, AITarget* reference, float cosThreshold);

// Like Behavior_GetObjectExtent, with the values that target keeps.
float GetAITargetEffectiveRadius(AITarget* target);

// Zero for null.
Vector ForwardDirectionOrZero(const IObjInspect* iface);

// 0 for null.
double GetIfaceSpeed(const IObjInspect* iface);

Vector* ComputeShapeBiasedAvoidDirection(Vector* out, const AITarget* elem, const IObjInspect* target);

double EstimateTurnCircleApproachCost(const IObjInspect* iface, const Vector& point,
                                      float angularSpeed, float linearSpeed);

// 0 for null or after an error.
unsigned GetObjectTypeOrZero(const IObjInspect* iface);

// outFrame has the columns right, up and -direction. It stays as it is if the result is false.
// Without reference y is up.
bool BuildPerpendicularFrame(const Vector& direction, Matrix* outFrame, float dotThreshold, const Vector* reference);

// Without obj the result is command.
Vector* LimitAxisThrottleForTurn(Vector& out, const IObjInspect* obj, Vector command,
                                            const Matrix* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend);

// The space of bankVector in ComputeBankedSteeringFrame.
enum BankVectorSpace : unsigned char
{
    BANK_VECTOR_LOCAL = 0,
    BANK_VECTOR_WORLD = 1,
};

// elem is the own ship.
bool ComputeBankedSteeringFrame(AITarget* elem, const Vector& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode);

// The centre of the physical sphere. The origin for null or after an error.
void GetIfacePositionOrZero(Vector* outPos, const IObjInspect* iface);
