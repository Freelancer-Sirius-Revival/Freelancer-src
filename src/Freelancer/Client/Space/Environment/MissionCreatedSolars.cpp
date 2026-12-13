// Loader of Universe\MissionCreatedSolars.ini, on first use.
//
// The data and its readers are described in MissionCreatedSolars.h.
//
// Retail: freelancer.exe, the MissionCreatedSolars loader.

#include "MissionCreatedSolars.h"

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"

#include <map>

std::vector<MissionCreatedSolar> g_MissionCreatedSolars;
unsigned char g_MissionCreatedSolarsLoaded = 0;

// Attempt the load only once, even if the file is absent. One section can supply several bases.
// Retail: 0x00476c40
void LoadMissionCreatedSolars()
{
    if (g_MissionCreatedSolarsLoaded != 0)
        return;

    // The latch first, then the path against no file system.
    char path[MAX_PATH];
    g_MissionCreatedSolarsLoaded = 1;
    GetFileSysPath(path, "Universe\\MissionCreatedSolars.ini", nullptr);

    INIReader reader;
    if (!reader.Open(path, false))
        return;

    unsigned baseID = 0;
    int idsInfo = 0;
    Vector pos = {0.0f, 0.0f, 0.0f};
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("MissionCreatedSolar"))
            continue;

        bool hasBase = false;
        bool hasInfo = false;
        bool hasPos = false;
        while (reader.ReadValue())
        {
            if (reader.IsValue("base"))
            {
                baseID = CreateID(reader.GetValueString());
                hasBase = true;
            }
            else if (reader.IsValue("ids_info"))
            {
                idsInfo = (int)reader.GetValueFloat(0);
                hasInfo = true;
            }
            else if (reader.IsValue("pos"))
            {
                pos.x = reader.GetValueFloat(0);
                pos.y = reader.GetValueFloat(1);
                pos.z = reader.GetValueFloat(2);
                hasPos = true;
            }

            // All three seen -> push the record, start over (tested after every key).
            if (!hasBase || !hasInfo || !hasPos)
                continue;

            MissionCreatedSolar record;
            record.BaseID = baseID;
            record.Pos = pos;
            record.IDsInfo = idsInfo;
            g_MissionCreatedSolars.push_back(record);
            hasBase = false;
            hasInfo = false;
            hasPos = false;
        }
    }
}

// Cache the last infocard for each nickname independently of the base records.
bool FindMissionCreatedNonDockableSolar(unsigned nicknameID, int* outIDsInfo)
{
    // Nickname id -> ids_info, read on the first call.
    static std::map<unsigned, int> s_InfoByNickname;
    static bool s_Loaded = false;
    if (!s_Loaded)
    {
        s_Loaded = true;
        char path[MAX_PATH];
        GetFileSysPath(path, "Universe\\MissionCreatedSolars.ini", nullptr);
        INIReader reader;
        if (reader.Open(path, false))
        {
            while (reader.ReadHeader())
            {
                if (!reader.IsHeader("MissionCreatedNonDockableSolar"))
                    continue;
                unsigned nickname = 0;
                int idsInfo = 0;
                while (reader.ReadValue())
                {
                    if (reader.IsValue("nickname"))
                        nickname = CreateID(reader.GetValueString());
                    else if (reader.IsValue("ids_info"))
                        idsInfo = reader.GetValueInt(0);
                }
                if (nickname != 0)
                    s_InfoByNickname[nickname] = idsInfo;
            }
        }
    }

    std::map<unsigned, int>::const_iterator const found = s_InfoByNickname.find(nicknameID);
    if (found == s_InfoByNickname.end())
        return false;
    *outIDsInfo = found->second;
    return true;
}

// Use the first matching base in file order. A miss leaves both outputs untouched.
// Retail: 0x00476fe0
bool FindMissionCreatedSolar(unsigned baseID, Vector* outPos, int* outIDsInfo)
{
    LoadMissionCreatedSolars();

    int const count = (int)g_MissionCreatedSolars.size();
    for (int index = 0; index < count; ++index)
    {
        MissionCreatedSolar const& record = g_MissionCreatedSolars[index];
        if (record.BaseID != baseID)
            continue;
        *outPos = record.Pos;
        *outIDsInfo = record.IDsInfo;
        return true;
    }
    return false;
}
