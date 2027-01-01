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
#include "INI/CommonFileNames.h"

#include <string>

namespace
{
    int s_DataConfigRefCount = 0;

    std::string GetDataPath(INIReader& reader)
    {
        char fullPath[PATH_CHARS];
        GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
        return fullPath;
    }

    void WarnWithoutRecords(int recordCount, const char* kind, INIReader& reader)
    {
        if (recordCount == 0)
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s file '%s' contains no new definitions.\n",
                  __FILE__, __LINE__, kind, GetDataPath(reader).c_str());
    }

    void DispatchDataValue(INIReader& reader, Archetype::ICliObjFactory* factory)
    {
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
            WarnWithoutRecords(Archetype::LoadEquipment(GetDataPath(reader).c_str(), false, factory),
                               "EQUIPMENT", reader);
        }
        else if (reader.IsValue("solar"))
        {
            WarnWithoutRecords(Archetype::LoadSolar(GetDataPath(reader).c_str(), false, factory),
                               "SOLAR", reader);
        }
        else if (reader.IsValue("ships"))
        {
            WarnWithoutRecords(Archetype::LoadShips(GetDataPath(reader).c_str(), false, factory),
                               "SHIPS", reader);
        }
        else if (reader.IsValue("asteroids"))
        {
            WarnWithoutRecords(Archetype::LoadAsteroids(GetDataPath(reader).c_str(), factory),
                               "ASTEROIDS", reader);
        }
        else if (reader.IsValue("loadouts"))
        {
            WarnWithoutRecords(Loadout::Load(GetDataPath(reader).c_str(), false), "LOADOUTS", reader);
        }
        else if (reader.IsValue("bodyparts"))
        {
            LoadBodypartDescriptions(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("costumes"))
        {
            LoadCostumeDescriptions(GetDataPath(reader).c_str());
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
            Reputation::Startup(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("explosions"))
        {
            WarnWithoutRecords(Archetype::LoadSimples(GetDataPath(reader).c_str(), false, factory),
                               "Explosion", reader);
        }
        else if (reader.IsValue("fuses"))
        {
            FuseDB::AddFuseINIFile(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("WeaponModDB"))
        {
            WeaponModDBLoad(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("hardpoint_types"))
        {
            HardpointTypesLoad(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("collision_groups"))
        {
            CollisionGroupTypesLoad(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("NewCharDB"))
        {
            NewChar::g_TheDB->Load(GetDataPath(reader).c_str());
        }
        else if (reader.IsValue("RtcSlider"))
        {
            RtcSlider::Load(GetDataPath(reader).c_str());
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
                if (progress != nullptr && progress->OnProgress(reader.GetValueString()) != 0)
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
        reader.WarnUnknownNames(FREELANCER_INI_NAMES);
        abort = ReadDataSections(reader, factory, progress);
        if (!abort)
            Archetype::CheckExplosionNames();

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
