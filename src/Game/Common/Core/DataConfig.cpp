// DataConfig: reads the [Data] section of the game's ini file at start-up, passes each entry to
// its loader, and loads the AI state graphs; shutdown frees what was loaded.
//
// Start-up and shutdown are reference counted. The declarations are in DataConfig.h.
//
// Retail: Common.dll, Common\DataConfig.cpp.

#include "Common/DataConfig.h"
#include "Common/Archetype.h"
#include "Common/Fuse.h"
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
    const char DATA_CONFIG_SOURCE[] = "E:\\FL\\Scratch\\Source\\Common\\DataConfig.cpp";
    const unsigned long PATH_CHARS = MAX_PATH;

    // The startup refcount.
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

    int CallProgressCb(DataConfig::CProgressCB* progress, char const* valueString)
    {
        return progress->OnProgress(valueString);
    }

    // Handles one [Data] entry in file order. Unknown keys are ignored.
    void DispatchDataValue(INIReader& reader, Archetype::ICliObjFactory* factory)
    {
        char fullPath[PATH_CHARS];

        if (reader.IsValue("universe"))
        {
            // Relative path — Universe::Startup does GetFileSysPath internally.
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
                g_Fdump(FDUMP_WARNING, FMT_EQUIPMENT_EMPTY, DATA_CONFIG_SOURCE, 0x5c, fullPath);
            }
        }
        else if (reader.IsValue("solar"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadSolar(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_SOLAR_EMPTY, DATA_CONFIG_SOURCE, 0x68, fullPath);
            }
        }
        else if (reader.IsValue("ships"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadShips(fullPath, false, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_SHIPS_EMPTY, DATA_CONFIG_SOURCE, 0x75, fullPath);
            }
        }
        else if (reader.IsValue("asteroids"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Archetype::LoadAsteroids(fullPath, factory) == 0)
            {
                g_Fdump(FDUMP_WARNING, FMT_ASTEROIDS_EMPTY, DATA_CONFIG_SOURCE, 0x82, fullPath);
            }
        }
        else if (reader.IsValue("loadouts"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            if (Loadout::Load(fullPath, false) == 0)
            {
                // Called through the FDUMP pointer with no test.
                g_Fdump(FDUMP_WARNING, FMT_LOADOUTS_EMPTY, DATA_CONFIG_SOURCE, 0x8e, fullPath);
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
                g_Fdump(FDUMP_WARNING, FMT_EXPLOSIONS_EMPTY, DATA_CONFIG_SOURCE, 0xd3, fullPath);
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
        else if (reader.IsValue("NewCharDB"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            // No null test.
            NewChar::g_TheDB->Load(fullPath);
        }
        else if (reader.IsValue("RtcSlider"))
        {
            GetFileSysPath(fullPath, reader.GetValueString(), nullptr);
            RtcSlider::Load(fullPath);
        }
        // decomp_extended: read before every other entry (DecompExtended::LoadAtStart).
    }
} // namespace

// Only the first call loads data. A nonzero return means the progress callback
// stopped loading, while a failed open still returns zero.
// Retail: 0x06308e60
int __cdecl DataConfig::Startup(char const* iniPath, Archetype::ICliObjFactory* factory,
                                CProgressCB* progress)
{
    if (s_DataConfigRefCount != 0)
    {
        s_DataConfigRefCount += 1;
        return 0;
    }

    // Incremented before the open (a failed open still counts).
    s_DataConfigRefCount = 1;

    // Decomp-only: the game's FDUMP handler is in place by now, so the decomp_extended error lines
    // kept so far go out. The decomp's own settings (docs/ini/decomp_extended.md) are read before
    // every other [Data] entry, unless the host read them at process start.
    DecompExtended::ReportCollected();
    DecompExtended::LoadAtStart(iniPath, nullptr);

    INIReader reader;
    bool abort = false;
    if (reader.Open(iniPath, false))
    {
        if (reader.ReadHeader())
        {
            do
            {
                // The abort byte is tested before each section.
                if (abort)
                    break;

                if (!reader.IsHeader("Data") || !reader.ReadValue())
                    continue;

                do
                {
                    // And before each value.
                    if (abort)
                        break;

                    // A non-zero callback answer aborts: the value is not dispatched, but
                    // the reader still advances once more before the loops leave.
                    if (progress != nullptr &&
                        CallProgressCb(progress, reader.GetValueString()) != 0)
                    {
                        abort = true;
                        continue;
                    }

                    DispatchDataValue(reader, factory);
                } while (reader.ReadValue());
            } while (reader.ReadHeader());
        }

        // After a successful open (even on a progress-callback abort): the state_graph binary.
        char stateGraphPath[PATH_CHARS];
        GetFileSysPath(stateGraphPath, "AI\\state_graph.db", nullptr);
        pub::StateGraph::LoadFromFile(stateGraphPath);
    }

    return abort ? 1 : 0;
}

// Shutdown without Startup goes to -1 and skips the teardown.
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
    // No null test.
    NewChar::g_TheDB->Shutdown();
}
