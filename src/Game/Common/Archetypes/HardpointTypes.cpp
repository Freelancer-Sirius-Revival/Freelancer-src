// The hardpoint types and the display of hardpoints that have several types, read from
// hardpoint_types.ini.
//
// The declarations are in HardpointTypes.h.
//
// Not in the original.

#include "Common/HardpointTypes.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "DACOM/CallDacomStricmp.h"
#include "DALib/DALib.h"

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Types and helpers local to this file.
namespace
{
    struct FilterEntry
    {
        const char* Text;
        HardpointFilter Value;
    };

    const FilterEntry FILTER_TABLE[] = {
        {"Filter_Weapons", HARDPOINT_FILTER_WEAPONS},
        {"Filter_Equipment", HARDPOINT_FILTER_EQUIPMENT},
        {"Filter_Ammo", HARDPOINT_FILTER_AMMO},
        {"Filter_CargoBay", HARDPOINT_FILTER_CARGO_BAY},
    };

    std::vector<HardpointType> s_HardpointTypes;
    HardpointCombinationMap s_HardpointCombinations;

    bool ReadFilter(INIReader& reader, unsigned index, HardpointFilter* outValue)
    {
        const char* name = reader.GetValueString(index);
        for (const FilterEntry& entry : FILTER_TABLE)
        {
            if (CallDacomStricmp(name, entry.Text) == 0)
            {
                *outValue = entry.Value;
                return true;
            }
        }
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s: Unknown inventory filter '%s'\n", __FILE__, __LINE__,
              reader.GetFileName(), name);
        return false;
    }

    // hp_type = <key>, <filter>, <ids name>, <ids info>, <class ids>. An unknown filter swallows
    // the line. A repeated key is not looked for.
    void ReadHardpointType(INIReader& reader)
    {
        HardpointType type;
        type.NicknameID = CreateNicknameID(reader.GetValueString(0));
        if (!ReadFilter(reader, 1, &type.Display.Filter))
            return;
        type.Display.IDsName = reader.GetValueInt(2);
        type.Display.IDsInfo = reader.GetValueInt(3);
        type.IDsClass = reader.GetValueInt(4);
        s_HardpointTypes.push_back(type);
    }

    // hp_combination = <filter>, <ids name>, <ids info>, <key>, ... An unknown filter swallows
    // the line. The last line of the same types counts.
    void ReadHardpointCombination(INIReader& reader)
    {
        HardpointDisplay display;
        if (!ReadFilter(reader, 0, &display.Filter))
            return;
        display.IDsName = reader.GetValueInt(1);
        display.IDsInfo = reader.GetValueInt(2);

        std::set<unsigned> types;
        for (unsigned index = 3; !reader.IsValueEmpty(index); ++index)
            types.insert(CreateID(reader.GetValueString(index)));
        s_HardpointCombinations[types] = display;
    }
} // namespace

// The path is opened as given.
void __cdecl HardpointTypesLoad(const char* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to open HardpointTypes file %s.", __FILE__, __LINE__, path);
        return;
    }

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("HardpointTypes"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("hp_type"))
                    ReadHardpointType(reader);
            }
        }
        else if (reader.IsHeader("HpTypeCombinedDisplay"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("hp_combination"))
                    ReadHardpointCombination(reader);
            }
        }
    }
}

void __cdecl HardpointTypesDestroy()
{
    s_HardpointTypes.clear();
    s_HardpointCombinations.clear();
}

const std::vector<HardpointType>& __cdecl HardpointTypesGet()
{
    return s_HardpointTypes;
}

const HardpointCombinationMap& __cdecl HardpointCombinationsGet()
{
    return s_HardpointCombinations;
}

const HardpointType* __cdecl HardpointTypeFind(unsigned nicknameID)
{
    for (const HardpointType& type : s_HardpointTypes)
    {
        if (type.NicknameID == nicknameID)
            return &type;
    }
    return nullptr;
}

const HardpointDisplay* __cdecl HardpointDisplayFind(const std::set<unsigned>& typeIDs)
{
    const HardpointCombinationMap::const_iterator combination = s_HardpointCombinations.find(typeIDs);
    if (combination != s_HardpointCombinations.end())
        return &combination->second;

    const int last = HardpointDisplayOrder(typeIDs);
    return last != -1 ? &s_HardpointTypes[last].Display : nullptr;
}

int __cdecl HardpointDisplayOrder(const std::set<unsigned>& typeIDs)
{
    int last = -1;
    for (int index = 0; index < (int)s_HardpointTypes.size(); ++index)
    {
        if (typeIDs.count(s_HardpointTypes[index].NicknameID) != 0)
            last = index;
    }
    return last;
}
