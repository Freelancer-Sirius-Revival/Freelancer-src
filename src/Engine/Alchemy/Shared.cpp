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

    void FixColideFieldAlias(char* name)
    {
        if (std::strcmp(name, COLIDE_TYPO) == 0)
            std::strcpy(name, COLLIDE_FIXED);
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
