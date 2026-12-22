// Shared constants, globals and helpers of the effects module: name CRC, strings and FDUMP,
// field defaults, the module's component pointers, and math helpers. It includes the
// declarations of the ALE node-library readers and writers (NodeLibraryFile.h); those of the
// pools and the draw context come with AlchemyInternal.h (AppearancePool.h, AlDrawContext.h).
//
// The globals are defined in Shared.cpp.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "NodeLibraryFile.h"
#include "Decomp/BitCast.h"


namespace AlchemyImpl
{
    // ---- Constants ----------------------------------------------------
    // GR_INTERFACE_UNSUPPORTED / GR_OUT_OF_MEMORY are DACOM-wide and come from DACOM.h;
    // only alchemy's own ALE codes live here.
    constexpr Genresult GR_ALE_LOAD_FAIL = (Genresult)0xFFFFFFFA;
    constexpr Genresult GR_ALE_CREATE_FAIL = (Genresult)0xFFFFFFF8;
    // CAlchemy::FindNode: no node has the searched instance-name hash.
    constexpr Genresult GR_NODE_NOT_FOUND = (Genresult)0xFFFFFFF8;
    // A slot the object does not implement (GetBoundingSphere on a node without a sphere,
    // GetKeyFactoryName on a flat ramp); nothing is written.
    constexpr Genresult GR_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;

    extern const char FX_NODE_FACTORY[];
    extern const char ALE_LEAVE_NODE[];
    // Used as an array bound (char name[ALE_NAME_MAX]) across translation
    // units, so it must be a real constant expression, not an extern const.
    constexpr unsigned long ALE_NAME_MAX = 0x100;

    // Node_ClassName, the first property of every node's set (NodePropertySet.cpp's base table).
    constexpr unsigned long NODE_CLASS_NAME_HASH = 0xF54EF296;
    // Node_Name, the node's instance name (the second property of every node's set).
    constexpr unsigned long NODE_NAME_HASH = 0xEFA8CE01;
    // Emitter_LODCurve and Appearance_LODCurve, the LOD curves of emitters and appearances.
    constexpr unsigned long EMITTER_LOD_CURVE_HASH = 0xFE077E05;
    constexpr unsigned long APPEARANCE_LOD_CURVE_HASH = 0x0C53B008;

    // The red, green and blue of the key a colour ramp gets when it is made without one.
    constexpr float DEFAULT_COLOR_KEY_GREY = 0.8f;

    extern const char FDUMP_ERROR_FMT[];
    extern const char FDUMP_WARNING_FMT[];


    // ---- Shared globals -------------------------------------------------
    extern char g_ResolvedName[0x100];
    extern char g_NodeLibraryResolvedName[0x100];
    extern char g_EffectResolvedName[0x100];

    extern IAlchemy* g_EffectAlchemy;
    extern IFxNodeLibrary* g_EffectNodeLibrary;
    extern IAlchemy* g_InitializedAlchemy;
    // The runtime borrows the client's factory. GetMeshFactory returns an owned reference.
    extern IFxMeshFactory* g_FXMeshFactory;
    // IFxRuntime's Bind* stores (no AddRef): the IAlchemy, a pointer whose type is not known,
    // and the IFxEffectLibrary. The particle appearance's child-effect spawn reads
    // g_RuntimeAlchemy and g_RuntimeEffectLibrary directly.
    extern IAlchemy* g_RuntimeAlchemy;
    extern void* g_RuntimeUnknown;
    extern IFxEffectLibrary* g_RuntimeEffectLibrary;
    extern CI3DMathEngine* g_G3DMath;    // filled by Acquire3DMath
    extern IDAComponent* g_RootNode;  // GetRootNode / detach root
    // ---- CRC / hash / string helpers ------------------------------------
    unsigned long HashNameCRC(const char* name);
    void CopyCString(char* dest, unsigned long destChars, const char* src);
    void FixColideFieldAlias(char* name);

    // ---- FDUMP helpers ----------------------------------------------------
    void FdumpAlchemyError(const char* file, int line, const char* message);
    void FdumpAlchemyWarning(const char* file, int line, const char* message);
    void FdumpDrawContextError(const char* file, int line, const char* message);
    bool NameEqual(const char* left, const char* right);

    // A node library lookup's hit: the prototype's IGenericFx::CloneNode. The entry's name
    // is the instance-name key, not a DACOM class name.
    Genresult InstantiateFromNodeLibPrototype(IDAComponent* prototype, IDAComponent** out);

    // Defined in GenericFXObjectBase.h, which includes this header.
    class CGenericFXObjectBase;

    // Typed Release-and-null for a smart-pointer member: release a non-null pointer, null
    // the slot.
    template <typename InterfaceType>
    void ReleaseDescriptorSlot(InterfaceType*& slot)
    {
        if (slot != nullptr)
        {
            slot->Release();
            slot = nullptr;
        }
    }

    // ---- Particle / math helpers -------------------------------------------
    // Subtract half the float's signed bit pattern to seed the Newton step.
    constexpr int INV_SQRT_SEED = 0x5f3759df;

    // Only the seed uses the rounded squared length. The Newton step uses the full sum
    // unless the appearance already rounded it while building the particle axis.
    inline double AppearanceInverseLength(double lengthSquared, const float& rounded)
    {
        const std::int32_t bits = BitCast<std::int32_t>(rounded);
        const std::uint32_t guessBits = INV_SQRT_SEED - (std::uint32_t)(bits >> 1);
        const float guess = BitCast<float>(guessBits);
        const double guessSquared = (double)guess * guess;
        return (1.5 - ((guessSquared * lengthSquared) * 0.5)) * guess;
    }

    inline double AppearanceInverseLength(const float& lengthSquared)
    {
        return AppearanceInverseLength(lengthSquared, lengthSquared);
    }

    // Fades a quad out while its view changes from 30 to 10 degrees off edge-on; facing is 1 when
    // it is seen edge-on. False when it is not drawn at all. NaN leaves alpha as it is.
    inline bool FadeByViewingAngle(double facing, float& alpha)
    {
        const float FACING_CULL = 0.9848077f;      // cos 10 degrees
        const float FACING_FADE = 0.8660254f;      // cos 30 degrees
        const float FACING_FADE_SCALE = 8.418759f; // 1 / (FACING_CULL - FACING_FADE)
        // The first test uses the unrounded value.
        const float roundedFacing = (float)facing;
        if (facing > FACING_CULL)
            return false;
        if (roundedFacing > FACING_FADE)
        {
            const double fade = ((double)FACING_CULL - roundedFacing) * FACING_FADE_SCALE;
            alpha = (float)(((double)alpha * fade) * fade);
        }
        return true;
    }

    // v with length 1; the y axis when v is not longer than 1e-6.
    inline Vector NormalizeOrY(const Vector& v)
    {
        const float MIN_LENGTH = 1e-6f;
        return Length(v) > MIN_LENGTH ? Normalize(v) : Vector{0.0f, 1.0f, 0.0f};
    }

    // The MergeBoundingSphere centre moves towards a new sphere only when the two centres are
    // farther apart than this.
    constexpr double BOUNDS_MERGE_MIN_DISTANCE = 1e-6;
    // Grows sphere to the smallest sphere around itself and other.
    void MergeBoundingSphere(BoundingSphere& sphere, const BoundingSphere& other);

    void FillIdentity3X3(Matrix* out);
    void LerpVel3(Vector& vel, const Vector& target, float alpha);
    void LerpVel3(Vector& vel, double targetX, float targetY, float targetZ, float alpha);
    // ---- 3D-math / mesh-pose helpers ---------------------------------------
    // The module's one lazily created engine.
    CI3DMathEngine* Shared3DMath();
    CI3DMathEngine* Acquire3DMath();
    // The node-transform cache (flags, local and world transforms, Node_Transform) lives in
    // CGenericFXObjectBase (GetNodeTransform / SetNodeTransform / ComposeNodeTransform,
    // GenericFXObjectBase.h).


} // namespace AlchemyImpl
