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
    float const lenSqImage = (float)lenSq;
    int bits = BitCast<int>(lenSqImage);
    bits = FAST_INV_SQRT_SEED - (bits >> 1);
    float const guess = BitCast<float>(bits);
    double const refined = (1.5f - (double)guess * guess * lenSq * 0.5f) * guess;
    return refined * lenSq;
}

// The names give the order of the additions. It decides the last bit, which reaches the movement
// of the ships.
inline double DotZyx(Vector const& a, Vector const& b)
{
    return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
}

inline double LengthSquaredZyx(Vector const& v)
{
    return DotZyx(v, v);
}

inline double DistanceSquaredZyx(Vector const& a, Vector const& b)
{
    double const dx = (double)a.x - b.x;
    double const dy = (double)a.y - b.y;
    double const dz = (double)a.z - b.z;
    return (dz * dz + dy * dy) + dx * dx;
}

inline double DistanceSquaredXzy(Vector const& a, Vector const& b)
{
    double const dx = (double)a.x - b.x;
    double const dy = (double)a.y - b.y;
    double const dz = (double)a.z - b.z;
    return (dx * dx + dz * dz) + dy * dy;
}

// An estimate, up to 0.2% too low.
inline double FastDistance(Vector const& a, Vector const& b)
{
    return FastLength(DistanceSquaredZyx(a, b));
}

// Advances timer by dt. True once per period, in seconds. The rest of the time stays in timer.
inline bool AdvancePeriodicTimer(float& timer, float dt, float period)
{
    double const sum = (double)dt + (double)timer;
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
    double const inv = 1.0 / std::sqrt(LengthSquaredZyx(v));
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
inline double ClampedDot3(Vector const& a, Vector const& b)
{
    return ClampCos11(DotZyx(a, b));
}

inline Matrix MatrixFromColumns(Vector const& x, Vector const& y, Vector const& z)
{
    return Matrix(x.x, y.x, z.x,
                  x.y, y.y, z.y,
                  x.z, y.z, z.z);
}

Vector CachedIfacePosition(SystemManager* sys);
Matrix const* IfaceOrientation(SystemManager const* sys);

void SteeringFrameFromRelativeDir(Matrix& out, Matrix const& reference, Vector const& relDir, Vector const& upHint);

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

bool RaySphereIntersect(Vector const& rayOrigin, Vector const& rayDir, Vector const& sphereCenter, float const& radius, float* outT);

// The box is centred at the origin. tMin and tMax are the range on the ray, which gets shorter.
bool RayAABBIntersect(Vector const& localOrigin, Vector const& localDir, Vector const& halfExtent, float& tMin, float& tMax);

enum RayBoxHit
{
    RAY_BOX_MISS = 0,
    RAY_BOX_INSIDE = 1,   // only the exit is known
    RAY_BOX_ENTER = 2,    // entry and exit
};
// outPoints needs room for two points.
bool RayOrientedBoxIntersect(Vector const& rayOrigin, Vector const& rayDir, OrientedBox const& box, int* outHitType, Vector* outPoints);

// aabbMinMax has the order of AabbIndex.
bool RayTransformedBoxNearestHit(Vector const& rayOrigin, Vector const& rayDir,
                                            Transform const& xform, float const* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside);

// Makes dir a unit vector unless alreadyNormalized is set.
void BuildPerpendicularBasis(Vector* outTangent, Vector* outBitangent, Vector* dir, bool alreadyNormalized);

// The capsule goes from segStart to segStart + segDir. Returns the number of hits.
int RaySegmentCapsuleIntersect(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, float* outT);

bool RaySegmentCapsuleFirstHit(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, Vector* outPoint);

// The capsule goes from segStart to segStart + segDir.
bool PointInCapsule(Vector const& point, float radius, Vector const& segStart, Vector const& segDir);

bool SweptSphereCollisionTime(float radiusA, Vector const& a0, Vector const& a1,
                                          float radiusB, Vector const& b0, Vector const& b1, float* outT);

// Both return 0 for null.
double BearingAngleToIface(IObjInspect const* self, IObjInspect const* target);

double BearingAngleToPoint(IObjInspect const* self, Vector const& comparisonPoint);

// out has the columns right, up and -forward.
void BuildOrientationBasis(Matrix& out, Matrix const& reference, Vector const& forward, Vector const* upHint);

Matrix* BuildRandomSpreadFrame(Matrix& out, Matrix const& reference,
                                          float spreadAngle, float bankAngle);

// The boxes have the order of AabbIndex.
bool TransformedBoxesIntersect(Transform const& xformA, float const* aabbA, Transform const& xformB, float const* aabbB);

bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold);
double GetInterceptClearance(AITarget* elem, AITarget* target);

// For callers that have no AITarget for the target.
bool IsWithinInterceptRangeOfIface(AITarget* elem, IObjInspect const* targetIface, float threshold);

double GetInterceptClearanceOfIface(AITarget* elem, IObjInspect const* targetIface);

// The cone points forward from iface. cosThreshold is the cosine of half its angle.
bool IsPointOutsideHeadingCone(Vector const& point, IObjInspect const* iface,
                                          float cosThreshold);

bool IsAlignedAndOutsideHeadingCone(AITarget* elem, IObjInspect const* targetIface,
                                    float cosThreshold);

double EstimateLeadInterceptDistance(AITarget* self, IObjInspect const* target);

double GetSignedRadialClearanceToPoint(AITarget* elem, Vector const& point);

bool IsTargetCoAlignedAndBehind(AITarget* target, AITarget* reference, float cosThreshold);

// Like Behavior_GetObjectExtent, with the values that target keeps.
float GetAITargetEffectiveRadius(AITarget* target);

// Zero for null.
Vector ForwardDirectionOrZero(IObjInspect const* iface);

// 0 for null.
double GetIfaceSpeed(IObjInspect const* iface);

Vector* ComputeShapeBiasedAvoidDirection(Vector* out, AITarget const* elem, IObjInspect const* target);

double EstimateTurnCircleApproachCost(IObjInspect const* iface, Vector const& point,
                                      float angularSpeed, float linearSpeed);

// 0 for null or after an error.
unsigned GetObjectTypeOrZero(IObjInspect const* iface);

// outFrame has the columns right, up and -direction. It stays as it is if the result is false.
// Without reference y is up.
bool BuildPerpendicularFrame(Vector const& direction, Matrix* outFrame, float dotThreshold, Vector const* reference);

// Without obj the result is command.
Vector* LimitAxisThrottleForTurn(Vector& out, IObjInspect const* obj, Vector command,
                                            Matrix const* targetFrame, float turnAngle,
                                            float referenceAngle, bool bankBlend);

// The space of bankVector in ComputeBankedSteeringFrame.
enum BankVectorSpace : unsigned char
{
    BANK_VECTOR_LOCAL = 0,
    BANK_VECTOR_WORLD = 1,
};

// elem is the own ship.
bool ComputeBankedSteeringFrame(AITarget* elem, Vector const& targetDir, Matrix& workingFrame, Vector& bankVector, unsigned char mode);

// The centre of the physical sphere. The origin for null or after an error.
void GetIfacePositionOrZero(Vector* outPos, IObjInspect const* iface);
