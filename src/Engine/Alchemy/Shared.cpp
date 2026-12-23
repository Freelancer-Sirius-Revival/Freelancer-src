// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp and FxNodeLibrary.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Decomp/MsvcrtCompat.h" // atoi of MSVCRT.DLL, which wraps where the UCRT saturates

#include <cmath>
#include <cstdio>
#include <cstring>

namespace AlchemyImpl
{
    const char FX_NODE_FACTORY[] = "FxNode";
    // A misspelt class name in old .ale files, and the correct one.
    static const char COLIDE_TYPO[] = "FxColideField";
    static const char COLLIDE_FIXED[] = "FxCollideField";
    const char ALE_LEAVE_NODE[] = "..";

    char g_ResolvedName[0x100];

    // Case-sensitive. The effect_crc of a VisEffect is this hash of the effect's name.
    // Retail: 0x0623ef70
    unsigned long HashNameCRC(const char* name)
    {
        return DACOM_CRC::GetCaseSensitiveCRC32(name);
    }

    const char* FindFreeName(const char* name, const std::function<bool(const char*)>& isUsed,
                             std::string* storage)
    {
        const char* current = name;
        std::string base;
        std::string extension;
        int number = 0;
        while (isUsed(current))
        {
            if (number == 0)
            {
                base = current;
                const size_t hashMark = base.rfind('#');
                if (hashMark != std::string::npos)
                {
                    number = MsvcrtAtoi(base.c_str() + hashMark + 1);
                    base.resize(hashMark);
                }
                const char* const dot = std::strrchr(current, '.');
                extension = dot != nullptr ? dot : "";
            }
            number = (int)((unsigned int)number + 1); // can wrap
            *storage = base + '#' + std::to_string(number) + extension;
            current = storage->c_str();
        }
        return current;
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

    IAlchemy* g_EffectAlchemy = nullptr;
    IFxNodeLibrary* g_EffectNodeLibrary = nullptr;
    IFxMeshFactory* g_FXMeshFactory = nullptr;
    IAlchemy* g_RuntimeAlchemy = nullptr;
    void* g_RuntimeUnknown = nullptr;
    IFxEffectLibrary* g_RuntimeEffectLibrary = nullptr;
    IDAComponent* g_RootNode = nullptr;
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
        const float MIN_DISTANCE = 1e-6f;
        if (distance > MIN_DISTANCE)
            sphere.Center += offset * ((radius - sphere.Radius) / distance);
        sphere.Radius = radius;
    }

} // namespace AlchemyImpl
