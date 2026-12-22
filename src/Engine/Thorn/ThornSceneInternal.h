// Helper functions that several source files of the Thorn scene share.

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

// Result can be source.
void NegateVector3(Vector* result, const Vector* source);

// Out9 can be in9.
void Transpose9(Matrix* out9, const Matrix* in9);

// For a frame whose rotation has no scale.
Transform InvertTransform(const Transform& csys);

// Replaces xform12 by its pose relative to csys.
void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12);
// The axes are ThornAxis values.
void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                    const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis);
void CopyLightProps(ThornLightProps* dst, const ThornLightProps* src);
// Out holds the current properties and receives the ones selected by the mask.
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, const volatile int* maskOwner, const float* u);
void LerpSpatialPosition(Vector* resultPosition, const Vector* from, const Vector* to, const float* scale);
void AccumulateAxisDelta(const float* animT, const float* angle, float* applied, float* delta);
// The angle is in degrees.
void ApplyAxisRotation(Matrix* orient9, const Quaternion& baseQuat4, int axisID, float deltaDeg);
void AddAttachOffset(Vector* result, const Vector* childPosition, const Vector* offsetVector, bool reverseStores);
// False when both points are the same.
bool BuildAttachLookDirection(Vector* directionOut, const Vector* target, const Vector* origin);
void InitializeEventFrameWords(Matrix* frame);

void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target);

void ConvertCompactLight(ThornLightProps* blob);


int LightColorToInteger(const float* value);



