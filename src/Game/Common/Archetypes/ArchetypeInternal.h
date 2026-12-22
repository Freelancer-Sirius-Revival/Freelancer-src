// Shared by the archetype files, not exported.
//
// Retail: Common.dll, Common\Archetype.cpp (one translation unit there).

#pragma once

#include "Common/Archetype.h"
#include "Common/EquipmentArchetype.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/CallDacomStricmp.h"

namespace Archetype
{
    namespace CmnArchetype
    {
        // The key of the engine's archetype functions.
        typedef NameKey EngineArchetypeName;

        CEquipmentArchetype* LookupLootAppearance(char const* name);

        // False for an unknown name, which leaves outValue as it is.
        bool TryLookupHPType(char const* name, unsigned* outValue);

        // Reads the "loot_appearance" key. False for any other key.
        bool ReadLootAppearance(INIReader& reader, CEquipmentArchetype*& out);

        // Reads the "rotation_inertia" key. The physics divides by the three values: false, with an
        // error line, if one of them is not above 0. owner is the name in the error line.
        bool ReadRotationInertia(INIReader& reader, char const* owner, float& outX, float& outY, float& outZ);

        // A null companion is skipped.
        void CliObjAddRef(ICliObj* companion);
        void CliObjRelease(ICliObj* companion);
    }

    using namespace CmnArchetype;
}
