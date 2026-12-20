// Declarations shared by the Thorn scene source files: the types and templates of the animation,
// csys, light and monitor-link helpers, and the declarations of the helper functions that more
// than one of ThornEvent.cpp, ThornEventPlayback.cpp, ThornEntity.cpp and ThornScene.cpp call
// (defined in ThornSceneHelpers.cpp, ThornEventMath.cpp and ThornLight.cpp).
//
// The helper functions have external linkage so that each is one function, as when the scene
// code was one file.

#pragma once

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

// All three components are read and negated before the first store, so result may be source.
void NegateVector3(Vector* result, const Vector* source);

// Every word is read before the first store, so out9 may be in9.
void Transpose9(Matrix* out9, const Matrix* in9);

// The inverse of a csys: the transposed rotation, and the position rotated by it (the math
// engine's TransposeTransform) and negated.
Transform InvertTransform(const Transform& csys);

// Calls the math engine directly; no wrapper guard runs first.
Genresult SceneMathTransform(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source);

Genresult SceneMathMulMatrix(CI3DMathEngine* math, Matrix* out, const Matrix* a, const Matrix* b);

// SPATIAL: the math engine's MatrixToQuaternion writes straight into the event-owned destination, so
// a later FP exception leaves the components already written.
void SpatialMatrixToQuaternion(CI3DMathEngine* math, Quaternion& destination, const void* source);

// The event playback's math helpers (ThornEventMath.cpp).
Genresult SceneMathMulTransform(CI3DMathEngine* math, Transform* out, const Transform* a, const Transform* b);
Genresult SceneMathRotate(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source);
// The inverse of csys times xform12, in place.
void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12);
// Look-at frame from a direction and the script's front and up axis IDs (0..5).
void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                    const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis);
// The AUDIO tick's lerps: both expect the progress on the x87 stack at entry.
void AudioLerpFloat(const float* from, const float* to, float* output);
double ComputeAudioLerpInteger(int from, int to);
// (To - From) * U + From.
void FogLerpFloat(const float* from, const float* to, const float* u, float* resultValue);
int FogLerpInteger(int from, int to, const float* u);
void CopyLightProps(ThornLightProps* dst, const ThornLightProps* src);
// The LIGHT tick's mask loop.
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, const volatile int* maskOwner, const float* u);
void Quat4ToMat9(Matrix* out9, const Quaternion* src4);
void SlerpQuat4(Quaternion* out4, const Quaternion& from4, const Quaternion& to4, const float* u);
void LerpSpatialPosition(Vector* resultPosition, const Vector* from, const Vector* to, const float* scale);
void AccumulateAxisDelta(const float* animT, const float* angle, float* applied, float* delta);
// The base quaternion's matrix rotated by deltaDeg about the axis axisID.
void ApplyAxisRotFpu(Matrix* orient9, const Quaternion& baseQuat4, int axisID, const float* deltaDeg);
void AddAttachOffset(Vector* result, const Vector* childPosition, const Vector* offsetVector, bool reverseStores);
// Target minus origin; false when its squared length is zero.
bool BuildAttachLookDirection(Vector* directionOut, const Vector* target, const Vector* origin);
void InitializeEventFrameWords(Matrix* frame);

// The script fields of a light (Color .. Infinite) to its D3DLIGHT8.
void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target);

void ConvertCompactLight(ThornLightProps* blob);


struct ThornSceneFogSnapshot
{
    unsigned int Prefix[THORN_SCENE_WORD_FOG];
    ThornFog8 Fog;
};
static_assert(sizeof(ThornSceneFogSnapshot) == THORN_SCENE_WORD_COUNT * sizeof(unsigned int),
              "packed scene snapshot");
static_assert(offsetof(ThornSceneFogSnapshot, Fog) == THORN_SCENE_WORD_FOG * sizeof(unsigned int),
              "packed fog offset");

int LightColorToInteger(const float* value);



