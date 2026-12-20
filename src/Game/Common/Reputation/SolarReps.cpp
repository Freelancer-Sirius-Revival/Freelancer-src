// Loading of the solar object vibes (reputation entries) from the system INI files.
//
// SolarReps::LoadObjectVibesFromSystemINI runs over each system file before the Zone and Object
// sections are parsed and seeds a Reputation::Vibe for every [Object] nickname, so that the
// Vibe::Verify gate in CSolar::ReadObj can pass; FindSolarRep looks one up. The object database
// itself (IObjDB) is declared in IObjDB.h.
//
// Retail: Common.dll.

#include "Common/IObjDB.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "ReputationInternal.h"

using CmnReputation::NO_VIBE_ID;

// Helpers local to this file.
namespace
{
    // Returns the vibe handle, which is the nickname id; Vibe::Alloc does
    // not write it back.
    // Retail: 0x062b8ab0
    int AllocObjectVibe(IDString const* nick, unsigned idsName, FixedString<16> const* group,
                        unsigned infocard, Archetype::CSolarArchetype const* arch)
    {
        int handle = (int)nick->ID;
        Reputation::Vibe::Alloc(handle);

        // The affiliation is set without a change notice.
        Reputation::Vibe::SetAffiliation(handle, Reputation::GetID(*group), false);

        FmtStr name;
        FmtStr pilotName;
        name.BeginMadLib(idsName);
        name.EndMadLib();
        Reputation::Vibe::SetName(handle, name, pilotName, nullptr);

        Reputation::Vibe::SetInfocard(handle, infocard);

        if (arch != nullptr)
            Reputation::Vibe::SetRank(handle, (unsigned)arch->Toughness);

        return handle;
    }

    // Register one solar by nickname. A section without a nickname yields no handle.
    // Retail: 0x062b8c20
    int LoadOneObjectSection(INIReader& reader)
    {
        IDString nick;
        nick.Clear();
        FixedString<16> group;
        group.Clear();
        unsigned idsName = 0;
        unsigned infocard = 0;
        Archetype::CSolarArchetype const* arch = nullptr;

        while (reader.ReadValue())
        {
            // The whole section is read. The original stopped once ids_name, nickname and group
            // were known, which skipped later infocard and archetype keys.
            if (reader.IsValue("nickname"))
            {
                nick.ID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ids_name"))
            {
                idsName = (unsigned)reader.GetValueInt(0);
            }
            else if (reader.IsValue("infocard_ids") || reader.IsValue("ids_info"))
            {
                infocard = (unsigned)reader.GetValueInt(0);
            }
            else if (reader.IsValue("group"))
            {
                group = reader.GetValueString();
            }
            else if (reader.IsValue("archetype"))
            {
                IDString archName;
                archName.ID = CreateID(reader.GetValueString());
                arch = Archetype::GetSolar(Archetype::GetAsteroidID(archName));
            }
        }

        if (nick.IsEmpty())
            return NO_VIBE_ID;
        return AllocObjectVibe(&nick, idsName, &group, infocard, arch);
    }
} // namespace

// Retail: 0x062b8a80
int __cdecl SolarReps::FindSolarRep(IDString const& id)
{
    if (Reputation::Vibe::Verify((int)id.ID))
        return (int)id.ID;
    return NO_VIBE_ID;
}

// Seed the system's solar reputation records before CSolar reads the objects.
// Retail: 0x062b8de0
void __cdecl Reputation::SolarReps::LoadObjectVibesFromSystemINI(INIReader& reader)
{
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Object"))
            LoadOneObjectSection(reader);
    }
}
