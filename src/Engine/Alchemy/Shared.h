// Constants, globals and helpers of the effects module.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"
#include "NodeLibraryFile.h"

#include <functional>
#include <string>

namespace AlchemyImpl
{
    // ---- Constants ----------------------------------------------------
    constexpr Genresult GR_ALE_LOAD_FAIL = (Genresult)0xFFFFFFFA;
    constexpr Genresult GR_ALE_CREATE_FAIL = (Genresult)0xFFFFFFF8;
    constexpr Genresult GR_NODE_NOT_FOUND = (Genresult)0xFFFFFFF8;
    // The object has no such function.
    constexpr Genresult GR_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;

    extern const char FX_NODE_FACTORY[];
    extern const char ALE_LEAVE_NODE[];
    constexpr unsigned long ALE_NAME_MAX = 0x100;

    // Node_ClassName.
    constexpr unsigned long NODE_CLASS_NAME_HASH = 0xF54EF296;
    // Node_Name.
    constexpr unsigned long NODE_NAME_HASH = 0xEFA8CE01;
    // Emitter_LODCurve and Appearance_LODCurve.
    constexpr unsigned long EMITTER_LOD_CURVE_HASH = 0xFE077E05;
    constexpr unsigned long APPEARANCE_LOD_CURVE_HASH = 0x0C53B008;

    // The red, green and blue of a new colour ramp.
    constexpr float DEFAULT_COLOR_KEY_GREY = 0.8f;

    extern const char FDUMP_ERROR_FMT[];
    extern const char FDUMP_WARNING_FMT[];

    // ---- Shared globals -------------------------------------------------
    extern char g_ResolvedName[0x100];

    extern IAlchemy* g_EffectAlchemy;
    extern IFxNodeLibrary* g_EffectNodeLibrary;
    extern IAlchemy* g_InitializedAlchemy;
    // Borrowed from the client. GetMeshFactory returns a counted reference.
    extern IFxMeshFactory* g_FXMeshFactory;
    // What the client bound through IFxRuntime. Borrowed.
    extern IAlchemy* g_RuntimeAlchemy;
    extern void* g_RuntimeUnknown;
    extern IFxEffectLibrary* g_RuntimeEffectLibrary;
    extern IDAComponent* g_RootNode;
    // ---- CRC / hash / string helpers ------------------------------------
    unsigned long HashNameCRC(const char* name);
    void CopyCString(char* dest, unsigned long destChars, const char* src);
    void FixColideFieldAlias(char* name);

    // ---- FDUMP helpers ----------------------------------------------------
    void FdumpAlchemyError(const char* file, int line, const char* message);
    void FdumpAlchemyWarning(const char* file, int line, const char* message);
    void FdumpDrawContextError(const char* file, int line, const char* message);

    class CGenericFXObjectBase;

    template <typename InterfaceType>
    void ReleaseDescriptorSlot(InterfaceType*& slot)
    {
        if (slot != nullptr)
        {
            slot->Release();
            slot = nullptr;
        }
    }

    // name itself when it is free, or name with the first free number, as in "name#2.ext". The
    // result can point into *storage.
    const char* FindFreeName(const char* name, const std::function<bool(const char*)>& isUsed,
                             std::string* storage);

    // *out receives a reference.
    template <typename InterfaceType>
    Genresult HandOut(const ComReference<InterfaceType>& object, InterfaceType** out)
    {
        *out = object.Pointer;
        object.Pointer->AddRef();
        return GR_OK;
    }

    // ---- Particle / math helpers -------------------------------------------
    // Fades a quad out while its view changes from 30 to 10 degrees off edge-on; facing is 1 when
    // it is seen edge-on. False when it is not drawn at all.
    inline bool FadeByViewingAngle(float facing, float& alpha)
    {
        const float FACING_CULL = 0.9848077f;      // cos 10 degrees
        const float FACING_FADE = 0.8660254f;      // cos 30 degrees
        if (facing > FACING_CULL)
            return false;
        if (facing > FACING_FADE)
        {
            const float fade = (FACING_CULL - facing) / (FACING_CULL - FACING_FADE);
            alpha *= fade * fade;
        }
        return true;
    }

    // v with length 1; the y axis when v is not longer than 1e-6.
    inline Vector NormalizeOrY(const Vector& v)
    {
        const float MIN_LENGTH = 1e-6f;
        return Length(v) > MIN_LENGTH ? Normalize(v) : Vector{0.0f, 1.0f, 0.0f};
    }

    // Grows sphere to the smallest sphere around itself and other.
    void MergeBoundingSphere(BoundingSphere& sphere, const BoundingSphere& other);

    void FillIdentity3X3(Matrix* out);

} // namespace AlchemyImpl
