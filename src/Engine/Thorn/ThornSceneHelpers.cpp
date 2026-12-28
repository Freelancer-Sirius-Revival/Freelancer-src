// Helper function of the Thorn scene: inversion of frames.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "X86Math/X86Math.h"

Transform InvertTransform(const Transform& csys)
{
    Transform inverse;
    inverse.rotation = Transpose(csys.rotation);
    inverse.translation = -InverseRotateVector(csys.rotation, csys.translation);
    return inverse;
}
