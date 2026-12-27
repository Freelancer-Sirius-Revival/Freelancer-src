// The loader of Universe\MissionCreatedSolars.ini.
//
// Retail: freelancer.exe, the MissionCreatedSolars loader.

#include "MissionCreatedSolars.h"

#include "Common/ClientFileNames.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"

#include <map>
#include <vector>

namespace
{
    // A base of a section [MissionCreatedSolar].
    struct MissionCreatedSolar
    {
        UniverseBaseID BaseID;
        Vector Pos;
        int IDsInfo;
    };

    // In the order of the file.
    std::vector<MissionCreatedSolar> s_MissionCreatedSolars;
    bool s_MissionCreatedSolarsLoaded = false;

    // Tries once, also when the file is missing. A section can have several bases.
    // Retail: 0x00476c40
    void LoadMissionCreatedSolars()
    {
        if (s_MissionCreatedSolarsLoaded)
            return;

        char path[MAX_PATH];
        s_MissionCreatedSolarsLoaded = true;
        GetFileSysPath(path, "Universe\\MissionCreatedSolars.ini", nullptr);

        INIReader reader;
        if (!reader.Open(path, false))
            return;
        reader.WarnUnknownNames(MISSION_CREATED_SOLAR_NAMES);

        UniverseBaseID baseID = NO_BASE_ID;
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
                    baseID = (UniverseBaseID)CreateID(reader.GetValueString());
                    hasBase = true;
                }
                else if (reader.IsValue("ids_info"))
                {
                    idsInfo = (int)reader.GetValueFloat(0);
                    hasInfo = true;
                }
                else if (reader.IsValue("pos"))
                {
                    pos = reader.GetVector();
                    hasPos = true;
                }

                // A base is complete with these three keys.
                if (!hasBase || !hasInfo || !hasPos)
                    continue;

                MissionCreatedSolar record;
                record.BaseID = baseID;
                record.Pos = pos;
                record.IDsInfo = idsInfo;
                s_MissionCreatedSolars.push_back(record);
                hasBase = false;
                hasInfo = false;
                hasPos = false;
            }
        }
    }
} // namespace

// From the sections [MissionCreatedNonDockableSolar].
bool FindMissionCreatedNonDockableSolar(unsigned nicknameID, int* outIDsInfo)
{
    // By nickname id.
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
            reader.WarnUnknownNames(KEYS_ONLY);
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

// The first base in the file with this id. The outputs stay unchanged when there is none.
// Retail: 0x00476fe0
bool FindMissionCreatedSolar(UniverseBaseID baseID, Vector* outPos, int* outIDsInfo)
{
    LoadMissionCreatedSolars();

    for (MissionCreatedSolar const& record : s_MissionCreatedSolars)
    {
        if (record.BaseID != baseID)
            continue;
        *outPos = record.Pos;
        *outIDsInfo = record.IDsInfo;
        return true;
    }
    return false;
}
