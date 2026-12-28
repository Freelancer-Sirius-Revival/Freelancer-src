// The loadout table and the readers of its lines.
//
// Retail: Common.dll, Common\Loadout.cpp.

#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Decomp/MsvcrtCompat.h"
#include "Core/MsvcrtAtof.h"
#include "DACOM/DACOM.h"

#include <map>

// Helpers local to this file.
namespace
{
    // A number is the archetype id, any other text a nickname.
    GameArchetypeID ParseArchToken(char const* text)
    {
        unsigned const asInt = MsvcrtAtoi(text);
        if (asInt != 0)
            return (GameArchetypeID)asInt;
        return (GameArchetypeID)CreateNicknameID(text);
    }
} // namespace

// Variables local to this file.
namespace
{
    std::map<unsigned, Loadout::Map> s_Loadouts;
} // namespace

// equip = archetype, hardpoint, health. Without a hardpoint the item is internal.
// Retail: 0x06311b70
bool __cdecl Loadout::ReadEquipLine(INIReader& reader, EquipDesc& desc)
{
    desc.SetEquipped(true);
    desc.SetCount(1);
    desc.SetArchID(ParseArchToken(reader.GetValueString(0)));

    if (reader.IsValueEmpty(1))
    {
        desc.MakeInternal();
    }
    else
    {
        CacheString hp;
        hp.Value = StringAlloc(reader.GetValueString(1), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(2))
        desc.SetStatus(reader.GetValueFloat(2));

    return true;
}

// cargo = archetype, count, hardpoint, health, mission. A number in place of the hardpoint ends the
// line.
// Retail: 0x06311c30
bool __cdecl Loadout::ReadCargoLine(INIReader& reader, EquipDesc& desc)
{
    desc.SetEquipped(false);
    desc.SetArchID(ParseArchToken(reader.GetValueString(0)));

    if (!reader.IsValueEmpty(1))
        desc.SetCount(reader.GetValueInt(1));

    if (reader.IsValueEmpty(2))
    {
        desc.MakeInternal();
    }
    else
    {
        if (MsvcrtAtof(reader.GetValueString(2)) != 0.0)
            return true;
        CacheString hp;
        hp.Value = StringAlloc(reader.GetValueString(2), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(3))
        desc.SetStatus(reader.GetValueFloat(3));

    if (!reader.IsValueEmpty(4))
        desc.Mission = reader.GetValueBool(4);

    return true;
}

// Returns the number of new loadouts. A known nickname replaces the existing loadout.
// Retail: 0x063115e0
int __cdecl Loadout::Load(char const* path, bool reload)
{
    (void)reload;
    size_t const saved = s_Loadouts.size();

    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to open Loadout file %s", __FILE__, __LINE__, path);
        return 0;
    }
    reader.WarnUnknownNames();

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("Loadout"))
            continue;

        Loadout::Map* current = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                if (current != nullptr)
                    continue;

                unsigned const nicknameID = CreateNicknameID(reader.GetValueString());
                Loadout::Map fresh;
                fresh.NicknameID = 0;
                fresh.ShipArchetypeID = NO_ARCHETYPE_ID;
                std::pair<std::map<unsigned, Loadout::Map>::iterator, bool> const inserted =
                    s_Loadouts.insert(std::pair<unsigned const, Loadout::Map>(nicknameID, fresh));
                current = &inserted.first->second;
                current->NicknameID = nicknameID;
                if (!inserted.second)
                {
                    current->Items.Clear();
                    current->IDMaker.Reset();
                    current->ShipArchetypeID = NO_ARCHETYPE_ID;
                }
            }
            else if (current == nullptr)
            {
                if (reader.IsValue("equip") || reader.IsValue("cargo"))
                {
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: %s: [Loadout] %s line before the nickname; the line "
                          "is left out\n",
                          __FILE__, __LINE__, reader.GetFileName(), reader.GetNamePtr());
                }
                else
                {
                    reader.AcceptName();
                }
            }
            else if (reader.IsValue("equip"))
            {
                current->Items.Add(EquipDesc());
                ReadEquipLine(reader, current->Items.Back());
                current->Items.Back().SetID(current->IDMaker.CreateEquipID());
            }
            else if (reader.IsValue("cargo"))
            {
                // An item that joined an existing one needs no id.
                EquipDesc desc;
                ReadCargoLine(reader, desc);
                bool const combinable = ArchIsCombinable(desc.ArchID) && desc.IsInternal();
                if (current->Items.AddEquipmentItem(desc, combinable) == 0)
                    current->Items.Back().SetID(current->IDMaker.CreateEquipID());
            }
            else if (reader.IsValue("archetype"))
            {
                // For the plugin interface (GetLoadoutArchetype).
                current->ShipArchetypeID = (GameArchetypeID)CreateNicknameID(reader.GetValueString());
            }
        }
    }

    return (int)(s_Loadouts.size() - saved);
}

// Retail: 0x06311ab0
void __cdecl Loadout::Free()
{
    s_Loadouts.clear();
}

// Retail: 0x06311580
Loadout::Map const* __cdecl Loadout::Get(unsigned int id)
{
    std::map<unsigned, Loadout::Map>::iterator found = s_Loadouts.find(id);
    if (found == s_Loadouts.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x063115d0
unsigned int __cdecl Loadout::GetID(char const* name)
{
    return CreateID(name);
}
