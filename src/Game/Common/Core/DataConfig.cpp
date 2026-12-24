// Reads the [Data] section of freelancer.ini and passes each value to the loader of its file.
// Retail: Common.dll, Common\DataConfig.cpp.

#include "Common/DataConfig.h"
#include "Common/Archetype.h"
#include "Common/CollisionGroupTypes.h"
#include "Common/Fuse.h"
#include "Common/HardpointTypes.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Common/WeaponModDB.h"
#include "Common/BaseData.h"
#include "Common/Constants.h"
#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Common/RTCSlider.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

// Helpers local to this file.
namespace
{
    const unsigned long PATH_CHARS = MAX_PATH;

    int s_DataConfigRefCount = 0;

    const char FMT_EQUIPMENT_EMPTY[] =
        "%s(%d) : *** WARNING: EQUIPMENT file '%s' contains no new definitions.\n";
    const char FMT_SOLAR_EMPTY[] =
        "%s(%d) : *** WARNING: SOLAR file '%s' contains no new definitions.\n";
    const char FMT_SHIPS_EMPTY[] =
        "%s(%d) : *** WARNING: SHIPS file '%s' contains no new definitions.\n";
    const char FMT_ASTEROIDS_EMPTY[] =
        "%s(%d) : *** WARNING: ASTEROIDS file '%s' contains no new definitions.\n";
    const char FMT_EXPLOSIONS_EMPTY[] =
        "%s(%d) : *** WARNING: Explosion file '%s' contains no new definitions.\n";
    const char FMT_LOADOUTS_EMPTY[] =
        "%s(%d) : *** WARNING: LOADOUTS file '%s' contains no new definitions.\n";

    int CallProgressCb(DataConfig::CProgressCB* progress, const char* valueString)
    {
        return progress->OnProgress(valueString);
    }

    void DispatchDataValue(INIReader& reader, Archetype::ICliObjFactory* factory)
    {
        char fullPath[PATH_CHARS];

        if (reader.IsValue("universe"))
        {
            // Startup makes the full path itself.
            Universe::Startup(reader.GetValueString());
        }
        else if (reader.IsValue("constants"))
        {
            ReadConstants(reader.GetValueString());
        }
        else if (reader.IsValue("equipment"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadEquipment(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_EQUIPMENT_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("solar"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadSolar(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_SOLAR_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("ships"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadShips(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_SHIPS_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("asteroids"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadAsteroids(fullPath, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_ASTEROIDS_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("loadouts"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Loadout::Load(fullPath, false) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_LOADOUTS_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("bodyparts"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            LoadBodypartDescriptions(fullPath);
        }
        else if (reader.IsValue("costumes"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            LoadCostumeDescriptions(fullPath);
        }
        else if (reader.IsValue("bases"))
        {
            BaseDataListLoad();
        }
        else if (reader.IsValue("goods"))
        {
            GoodListLoad(reader.GetValueString());
        }
        else if (reader.IsValue("markets"))
        {
            BaseDataListLoadMarketData(reader.GetValueString());
        }
        else if (reader.IsValue("PetalDB"))
        {
            PetalDBLoad(reader.GetValueString());
        }
        else if (reader.IsValue("Groups"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            Reputation::Startup(fullPath);
        }
        else if (reader.IsValue("explosions"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadSimples(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_EXPLOSIONS_EMPTY, __FILE__, __LINE__, fullPath);
            }
        }
        else if (reader.IsValue("fuses"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            FuseDB::AddFuseINIFile(fullPath);
        }
        else if (reader.IsValue("WeaponModDB"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            WeaponModDBLoad(fullPath);
        }
        else if (reader.IsValue("hardpoint_types"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            HardpointTypesLoad(fullPath);
        }
        else if (reader.IsValue("collision_groups"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            CollisionGroupTypesLoad(fullPath);
        }
        else if (reader.IsValue("NewCharDB"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            NewChar::g_TheDB->Load(fullPath);
        }
        else if (reader.IsValue("RtcSlider"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            RtcSlider::Load(fullPath);
        }
        // decomp_extended is read earlier, by DecompExtended::LoadAtStart.
    }

    // True when the callback ended the loading.
    bool ReadDataSections(INIReader& reader, Archetype::ICliObjFactory* factory,
                          DataConfig::CProgressCB* progress)
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Data"))
                continue;

            while (reader.ReadValue())
            {
                if (progress != nullptr && CallProgressCb(progress, reader.GetValueString()) != 0)
                    return true;

                DispatchDataValue(reader, factory);
            }
        }
        return false;
    }
} // namespace

// Only the first call loads. A file that cannot be opened gives 0.
// Retail: 0x06308e60
int __cdecl DataConfig::Startup(const char* iniPath, Archetype::ICliObjFactory* factory,
                                CProgressCB* progress)
{
    if (s_DataConfigRefCount != 0)
    {
        s_DataConfigRefCount += 1;
        return 0;
    }

    s_DataConfigRefCount = 1;

    // The host may have read the settings already. They must be set before the other files are
    // read.
    DecompExtended::ReportCollected();
    DecompExtended::LoadAtStart(iniPath, nullptr);

    INIReader reader;
    bool abort = false;
    if (reader.Open(iniPath, false))
    {
        abort = ReadDataSections(reader, factory, progress);

        char stateGraphPath[PATH_CHARS];
        GetFileSysPath(stateGraphPath, "AI\\state_graph.db", nullptr);
        pub::StateGraph::LoadFromFile(stateGraphPath);
    }

    return abort ? 1 : 0;
}

// Every Startup needs its Shutdown. The last one frees the data.
// Retail: 0x06309850
void __cdecl DataConfig::Shutdown()
{
    s_DataConfigRefCount -= 1;
    if (s_DataConfigRefCount != 0)
        return;

    pub::StateGraph::Free();
    Loadout::Free();
    Archetype::Free();
    Archetype::FreeExplosions();
    FreeCostumeDescriptions();
    GoodListDestroy();
    PetalDBDestroy();
    BaseDataListDestroy();
    Universe::Shutdown();
    Reputation::Shutdown();
    FuseDB::Shutdown();
    WeaponModDBDestroy();
    HardpointTypesDestroy();
    CollisionGroupTypesDestroy();
    NewChar::g_TheDB->Shutdown();
}
