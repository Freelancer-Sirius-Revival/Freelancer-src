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

#include <cstddef>

namespace Archetype
{
    namespace CmnArchetype
    {
        // The key of the engine's archetype functions.
        typedef NameKey EngineArchetypeName;

        // A name in the INI files and what it stands for.
        struct NamedValue
        {
            const char* Name;
            unsigned Value;
        };

        // Null for an unknown name. Upper and lower case are the same.
        template <std::size_t COUNT>
        const NamedValue* FindNamedValue(const NamedValue (&table)[COUNT], const char* name)
        {
            for (const NamedValue& entry : table)
            {
                if (CallDacomStricmp(name, entry.Name) == 0)
                    return &entry;
            }
            return nullptr;
        }

        CEquipmentArchetype* LookupLootAppearance(const char* name);

        // The name of the INI section that defines archetypes of this class.
        const char* SectionNameOf(AClassType classType);

        // Reads a hardpoint type of the current line. An unknown name leaves outValue as it is and is
        // logged with its section and with effect, which says what happens instead.
        bool ReadHPType(INIReader& reader, unsigned index, const IDString& nickname, const char* effect,
                        unsigned* outValue);
        // Adds the hardpoint types of the line to out. Unknown names are left out and logged.
        void ReadHPTypes(INIReader& reader, const IDString& nickname, std::vector<unsigned>& out);
        // "fuse, start offset, hit point threshold"
        GroupFuse ReadGroupFuse(INIReader& reader);

        // Reads the "loot_appearance" key. False for any other key.
        bool ReadLootAppearance(INIReader& reader, CEquipmentArchetype*& out);

        // Reads the "rotation_inertia" key. The physics divides by the three values: false, with an
        // error line, if one of them is not above 0. owner is the name in the error line.
        bool ReadRotationInertia(INIReader& reader, const char* owner, float& outX, float& outY, float& outZ);

        // A null companion is skipped.
        void CliObjAddRef(ICliObj* companion);
        void CliObjRelease(ICliObj* companion);

        // The "inherit" key: record takes the values of donor and keeps its own nickname and its
        // own companion, which inherits from the companion of donor.
        template <typename T>
        void InheritFrom(T& record, const T& donor)
        {
            ICliObj* const ownCompanion = record.Companion;
            // operator= releases the companion of record and refers to the one of donor.
            CliObjAddRef(ownCompanion);
            if (donor.Companion != nullptr)
                CliObjInherit(ownCompanion, donor.Companion);
            const IDString ownNickname = record.Nickname;

            record = donor;

            record.Nickname = ownNickname;
            CliObjRelease(record.Companion);
            record.Companion = ownCompanion;
        }
    }

    using namespace CmnArchetype;
}
