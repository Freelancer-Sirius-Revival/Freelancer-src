// Shared helpers of the effects module: the names, name CRC, FDUMP reporting, node-library
// prototypes, field defaults, the module's component pointers and the 3D-math engine.
// Declared in Shared.h.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp and FxNodeLibrary.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Decomp/BitCast.h"
#include "Render/ICamera.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

// alchemy.dll shared helpers, and the definitions of the globals declared in
// Shared.h.
namespace AlchemyImpl
{
    const char FX_NODE_FACTORY[] = "FxNode";
    // The misspelt field class name of old effect files and its correction (FixColideFieldAlias).
    static const char COLIDE_TYPO[] = "FxColideField";
    static const char COLLIDE_FIXED[] = "FxCollideField";
    const char ALE_LEAVE_NODE[] = "..";

    char g_ResolvedName[0x100];
    char g_NodeLibraryResolvedName[0x100];
    char g_EffectResolvedName[0x100];

    // Hash the original spelling. Effect and node lookups are case-sensitive. VisEffect effect_crc
    // is this hash of the ALE effect name.
    // Retail: 0x0623ef70
    unsigned long HashNameCRC(const char* name)
    {
        return DACOM_CRC::GetCaseSensitiveCRC32(name);
    }

    void CopyCString(char* dest, unsigned long destChars, const char* src)
    {
        if (dest == nullptr || destChars == 0)
            return;
        dest[0] = 0;
        if (src == nullptr)
            return;
        unsigned long index = 0;
        while (index + 1 < destChars && src[index] != 0)
        {
            dest[index] = src[index];
            index += 1;
        }
        dest[index] = 0;
    }

    // Correct the exact FxColideField spelling used by older ALE files.
    void FixColideFieldAlias(char* name)
    {
        if (name == nullptr)
            return;
        const char* typo = COLIDE_TYPO;
        unsigned long index = 0;
        while (typo[index] != 0)
        {
            if (name[index] != typo[index])
                return;
            index += 1;
        }
        if (name[index] != 0)
            return;
        CopyCString(name, ALE_NAME_MAX, COLLIDE_FIXED);
    }

    const char FDUMP_ERROR_FMT[] = "%s(%d) : ERROR:General:%s";
    const char FDUMP_WARNING_FMT[] = "%s(%d) : WARNING:General:%s";

    // DACOM's FDUMP pointer is statically initialised to DefaultFdump (DACOM.cpp), so it is
    // called unconditionally.
    void FdumpAlchemyError(const char* file, int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, FDUMP_ERROR_FMT, file, line, message);
    }

    void FdumpAlchemyWarning(const char* file, int line, const char* message)
    {
        g_Fdump(FDUMP_WARNING, FDUMP_WARNING_FMT, file, line, message);
    }

    void FdumpDrawContextError(const char* file, int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, FDUMP_ERROR_FMT, file, line, message);
    }

    // Neither name may be null.
    bool NameEqual(const char* left, const char* right)
    {
        return std::strcmp(left, right) == 0;
    }

    // The node library lookup's tail: the found entry's prototype is cloned
    // (IGenericFx::CloneNode) into out, with no QueryInterface, and that result is
    // returned as is.
    Genresult InstantiateFromNodeLibPrototype(IDAComponent* prototype, IDAComponent** out)
    {
        return AsFXNode(prototype)->CloneNode(out);
    }


    IAlchemy* g_EffectAlchemy = nullptr;
    IFxNodeLibrary* g_EffectNodeLibrary = nullptr;
    // The runtime borrows the client's factory. GetMeshFactory returns an owned reference.
    IFxMeshFactory* g_FXMeshFactory = nullptr;
    IAlchemy* g_RuntimeAlchemy = nullptr;
    void* g_RuntimeUnknown = nullptr;
    IFxEffectLibrary* g_RuntimeEffectLibrary = nullptr;
    CI3DMathEngine* g_G3DMath = nullptr;    // filled by Acquire3DMath
    IDAComponent* g_RootNode = nullptr;  // GetRootNode / detach root
    // An identity 3x3; a null out is ignored.
    // Retail: 0x06206c70
    void FillIdentity3X3(Matrix* out)
    {
        if (out == nullptr)
            return;
        MatrixSetIdentity(*out);
    }

    void MergeBoundingSphere(BoundingSphere& sphere, const BoundingSphere& other)
    {
        const Vector offset = other.Center - sphere.Center;
        const float distance = Length(offset);
        if (distance + sphere.Radius < other.Radius)
        {
            sphere = other;
            return;
        }
        if (distance + other.Radius < sphere.Radius)
            return;
        const float radius = (sphere.Radius + other.Radius + distance) * 0.5f;
        if (distance > BOUNDS_MERGE_MIN_DISTANCE)
            sphere.Center += offset * ((radius - sphere.Radius) / distance);
        sphere.Radius = radius;
    }

    // The lerp every field's ApplyFieldToVel repeats in place: one rounding per axis, at
    // the float store.
    void LerpVel3(Vector& vel, const Vector& target, float alpha)
    {
        LerpVel3(vel, (double)target.x, target.y, target.z, alpha);
    }

    // The same lerp when the x target never left the x87 stack (the radial and turbulence
    // fields): x stays double; y and z were rounded to float.
    void LerpVel3(Vector& vel, double targetX, float targetY, float targetZ, float alpha)
    {
        vel.x = (float)((targetX - vel.x) * alpha + vel.x);
        vel.y = (float)(((double)targetY - vel.y) * alpha + vel.y);
        vel.z = (float)(((double)targetZ - vel.z) * alpha + vel.z);
    }


    // The module's one lazily created engine.
    CI3DMathEngine* Shared3DMath()
    {
        static CI3DMathEngine* engine = nullptr;
        return MathEngineCached(engine);
    }

    // Cache this engine separately from Shared3DMath and retry failed acquisitions.
    CI3DMathEngine* Acquire3DMath()
    {
        if (g_G3DMath != nullptr)
            return g_G3DMath;
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
            return nullptr;
        MathDesc desc;
        desc.Size = sizeof(desc);
        desc.InterfaceName = "3DMathEngine";
        desc.implementation = nullptr;
        void* instance = nullptr;
        if (manager->CreateInstance(&desc, &instance) != GR_OK)
            return nullptr;
        g_G3DMath = static_cast<CI3DMathEngine*>(instance);
        return g_G3DMath;
    }

} // namespace AlchemyImpl
