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

// For a frame whose rotation has no scale.
Transform InvertTransform(const Transform& csys);

// Replaces xform12 by its pose relative to csys.
void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12);
// The axes are ThornAxis values. A column whose axis is unset keeps its value, so out9 must be
// initialized.
void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                    const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis);
// Out holds the current properties and receives the ones selected by the mask.
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, int mask, float u);
Vector LerpSpatialPosition(const Vector& from, const Vector& to, float scale);
// The change of the angle since the last call. applied is the angle turned so far.
float AccumulateAxisDelta(float progress, float angle, float& applied);
// The angle is in degrees.
Matrix ApplyAxisRotation(const Quaternion& baseQuat4, int axisID, float deltaDeg);
// False when both points are the same.
bool BuildAttachLookDirection(Vector* directionOut, const Vector& target, const Vector& origin);

void ConvertCompactLightToD3d(const ThornLightProps* source, D3DLight8* target);

void ConvertCompactLight(ThornLightProps* blob);

int LightColorToInteger(const float* value);
