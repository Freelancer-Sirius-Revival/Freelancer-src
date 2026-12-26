// Loads and searches InfocardMap.ini.
//
// Retail: freelancer.exe.

#include "InfocardMap.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"

#include <memory>

namespace
{
    // Null before InfocardMapCreate and after InfocardMapDestroy.
    std::unique_ptr<InfocardMap> s_InfocardMap;
} // namespace

// Retail: 0x004583a0
void InfocardMap::Load()
{
    char path[0x100];
    GetFileSysPath(path, "interface\\InfocardMap.ini", nullptr);
    INIReader reader;
    if (!reader.Open(path, false) || !reader.ReadHeader())
    {
        return;
    }
    reader.WarnUnknownNames();
    do
    {
        if (!reader.IsHeader("InfocardMapTable") || !reader.ReadValue())
        {
            continue;
        }
        do
        {
            if (!reader.IsValue("map"))
            {
                continue;
            }
            const unsigned key = (unsigned)(int)reader.GetValueFloat(0);
            InfocardMapEntry entry;
            entry.ExtraIDs = (int)reader.GetValueFloat(1);
            if (!reader.IsValueEmpty(2))
            {
                entry.ShowEquipment = (int)reader.GetValueFloat(2) != 0;
            }
            if (!reader.IsValueEmpty(3))
            {
                entry.ShowCommodities = (int)reader.GetValueFloat(3) != 0;
            }
            if (!reader.IsValueEmpty(4))
            {
                entry.ShowShips = (int)reader.GetValueFloat(4) != 0;
            }
            // The first line of a key counts.
            Entries.emplace(key, entry);
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

// Retail: 0x00458790
void InfocardMapCreate()
{
    if (s_InfocardMap != nullptr)
        return;
    s_InfocardMap = std::make_unique<InfocardMap>();
    s_InfocardMap->Load();
}

// Retail: 0x00458860
void InfocardMapDestroy()
{
    s_InfocardMap.reset();
}

// Retail: 0x00458890
const InfocardMapEntry* InfocardMapFind(unsigned key)
{
    if (s_InfocardMap == nullptr)
        return nullptr;
    const std::map<unsigned, InfocardMapEntry>::const_iterator it = s_InfocardMap->Entries.find(key);
    return it != s_InfocardMap->Entries.end() ? &it->second : nullptr;
}
