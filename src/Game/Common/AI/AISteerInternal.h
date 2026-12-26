// Geometry and steering functions that the AI source files share.

#pragma once

#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"
#include "Decomp/BitCast.h"
#include "Math/VectorX87.h"

#include <cmath>
#include <cstring>

namespace CmnAiSteer
{
    // Approximates the square root of lenSq. The rounding reaches the movement of the ships.
    inline double InlineFastLength(double lenSq)
    {
        const float lenSqImage = (float)lenSq;
        int bits = BitCast<int>(lenSqImage);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        const float guess = BitCast<float>(bits);
        const double refined = (1.5f - (double)guess * guess * lenSq * 0.5f) * guess;
        return refined * lenSq;
    }

    inline Vector Sub(const Vector& a, const Vector& b) { return Vector{ a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vector Add(const Vector& a, const Vector& b) { return Vector{ a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vector Scale(const Vector& a, float s) { return Vector{ a.x * s, a.y * s, a.z * s }; }

    inline double DotZyx(const Vector& a, const Vector& b)
    {
        return ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    }

    inline double ClampCos11(double v)
    {
        if (v > 1.0f)
            return 1.0f;
        if (v < -1.0f)
            return -1.0f;
        return v;
    }

    Vector CachedIfacePosition(SystemManager* sys);
    const Matrix* IfaceOrientation(const SystemManager* sys);

    void SteeringFrameFromRelativeDir(Matrix& out, const Matrix& reference, const Vector& relDir, const Vector& upHint);
}

#include "Common/AISteer.h"

// Turns rand() into a value from 0 to below 1.
constexpr float RAND_UNIT_SCALE = 1.0f / 32768.0f;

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
void BuildPerpendicularBasis(Vector* out1, Vector* out2, Vector* dir, bool alreadyNormalized);

// The capsule goes from segStart to segStart + segDir. Returns the number of hits.
int RaySegmentCapsuleIntersect(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, float* outT);

bool RaySegmentCapsuleFirstHit(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, Vector* outPoint);

// The capsule goes from segStart to segStart + segDir.
bool PointInCapsule(const Vector& point, float radius, const Vector& segStart, const Vector& segDir);

double ClampedDot3(const Vector& a, const Vector& b);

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
void GetNegatedIfaceDirection(Vector* outDir, const IObjInspect* iface);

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

// Chooses a direction from 1 to 4 that differs from the last one, with the weights of picker.
struct DirectionPicker;
int GenericWeightedPick(DirectionPicker& picker);
